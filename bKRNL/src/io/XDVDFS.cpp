#include "io/XDVDFS.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <format>
#include <optional>

namespace bkrnl::xdvdfs
{
    namespace
    {
        // The volume descriptor's sector, and the signature at its start and end.
        constexpr std::uint64_t DescriptorOffset = 32 * SectorSize;
        constexpr std::string_view Signature = "MICROSOFT*XBOX*MEDIA";
        constexpr std::size_t TrailingSignature = 0x7EC;
        // Where the game's volume starts in an image: alone, or after the video partition
        // of an XGD1, XGD2 or XGD3 disc.
        constexpr std::array<std::uint64_t, 4> VolumeOffsets{ 0, 0x18300000, 0xFD90000, 0x2080000 };
        // A directory entry before its name: left and right subtrees, in 4-byte units from
        // the directory's start, the data's sector and size, attributes and name length.
        constexpr std::size_t EntryHeaderSize = 14;
        constexpr std::uint8_t DirectoryAttribute = 0x10;
        // Bounds that a malformed image stops at.
        constexpr std::uint32_t MaxDepth = 64;
        constexpr std::uint64_t MaxDirectorySize = 16 << 20;

        template <typename T>
        T loadLittle(std::span<const std::byte> bytes, std::size_t offset) noexcept
        {
            T value;
            std::memcpy(&value, bytes.data() + offset, sizeof(T));
            return value;
        }

        bool readFully(const host::File& image, std::uint64_t offset, std::span<std::byte> buffer)
        {
            const auto read = image.read(offset, buffer);
            return read && *read == buffer.size();
        }

        // Makes relative a lookup key: lower-cased, '\'-separated, without empty components.
        std::string keyOf(std::string_view relative)
        {
            std::string key;
            std::size_t start = 0;
            while (start <= relative.size())
            {
                std::size_t end = relative.find_first_of("\\/", start);
                if (end == std::string_view::npos)
                {
                    end = relative.size();
                }
                if (end > start)
                {
                    if (!key.empty())
                    {
                        key.push_back('\\');
                    }
                    key += lowered(relative.substr(start, end - start));
                }
                start = end + 1;
            }
            return key;
        }
    }

    std::string lowered(std::string_view text)
    {
        std::string result(text);
        std::ranges::transform(result, result.begin(), [](unsigned char c)
        {
            return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        });
        return result;
    }

    bjit::Result<std::unique_ptr<FileSystem>> FileSystem::mount(const std::filesystem::path& path)
    {
        auto image = host::File::open(path, host::OpenMode::Existing, false, false);
        if (!image)
        {
            return bjit::fail(bjit::ErrorCode::FileNotReadable, std::format("cannot open the disc image {}", path.string()));
        }
        const auto status = image->status();
        if (!status)
        {
            return bjit::fail(bjit::ErrorCode::FileNotReadable, std::format("cannot read the disc image {}", path.string()));
        }
        std::array<std::byte, SectorSize> descriptor;
        for (const std::uint64_t base : VolumeOffsets)
        {
            if (base + DescriptorOffset + SectorSize > status->Size || !readFully(*image, base + DescriptorOffset, descriptor))
            {
                continue;
            }
            const auto hasSignature = [&](std::size_t offset)
            {
                return std::memcmp(descriptor.data() + offset, Signature.data(), Signature.size()) == 0;
            };
            if (!hasSignature(0) || !hasSignature(TrailingSignature))
            {
                continue;
            }
            std::unique_ptr<FileSystem> fileSystem(new FileSystem(std::move(*image), base));
            fileSystem->m_Capacity = status->Size - base;
            fileSystem->m_CreationTime = loadLittle<std::int64_t>(descriptor, 0x1C);
            fileSystem->m_Entries.push_back({ .Name = {}, .Sector = loadLittle<std::uint32_t>(descriptor, 0x14), .Size = loadLittle<std::uint32_t>(descriptor, 0x18), .Directory = true });
            if (!fileSystem->readDirectory(0, {}, 0))
            {
                return bjit::fail(bjit::ErrorCode::InvalidImage, std::format("the disc image {} has a malformed directory", path.string()));
            }
            return fileSystem;
        }
        return bjit::fail(bjit::ErrorCode::InvalidImage, std::format("{} is not an Xbox disc image", path.string()));
    }

    bool FileSystem::readDirectory(std::uint32_t index, const std::string& prefix, std::uint32_t depth)
    {
        if (depth > MaxDepth)
        {
            return false;
        }
        const Entry directory = m_Entries[index];
        std::vector<Entry> found;
        if (directory.Size != 0)
        {
            if (directory.Size > MaxDirectorySize)
            {
                return false;
            }
            std::vector<std::byte> extent(directory.Size);
            if (!readFully(m_Image, m_Base + std::uint64_t(directory.Sector) * SectorSize, extent))
            {
                return false;
            }
            // The entries form a binary tree from the first, sorted by name; in order, they are
            // the directory's listing. A directory without entries is padding.
            const auto header = [&](std::size_t offset) -> bool
            {
                if (offset + EntryHeaderSize > extent.size() || loadLittle<std::uint16_t>(extent, offset) == 0xFFFF)
                {
                    return false;
                }
                return offset + EntryHeaderSize + std::to_integer<std::uint8_t>(extent[offset + 13]) <= extent.size();
            };
            std::vector<bool> seen(extent.size() / 4, false);
            std::vector<std::size_t> pending;
            std::optional<std::size_t> node = header(0) ? std::optional<std::size_t>(0) : std::nullopt;
            while (node || !pending.empty())
            {
                while (node)
                {
                    if (!header(*node) || seen[*node / 4])
                    {
                        return false;
                    }
                    seen[*node / 4] = true;
                    pending.push_back(*node);
                    const std::uint16_t left = loadLittle<std::uint16_t>(extent, *node);
                    node = left != 0 ? std::optional<std::size_t>(std::size_t(left) * 4) : std::nullopt;
                }
                const std::size_t offset = pending.back();
                pending.pop_back();
                const auto nameLength = std::to_integer<std::uint8_t>(extent[offset + 13]);
                found.push_back({
                    .Name = std::string(reinterpret_cast<const char*>(extent.data() + offset + EntryHeaderSize), nameLength),
                    .Sector = loadLittle<std::uint32_t>(extent, offset + 4),
                    .Size = loadLittle<std::uint32_t>(extent, offset + 8),
                    .Directory = (std::to_integer<std::uint8_t>(extent[offset + 12]) & DirectoryAttribute) != 0,
                });
                const std::uint16_t right = loadLittle<std::uint16_t>(extent, offset + 2);
                node = right != 0 ? std::optional<std::size_t>(std::size_t(right) * 4) : std::nullopt;
            }
        }
        const auto first = static_cast<std::uint32_t>(m_Entries.size());
        m_Entries[index].FirstChild = static_cast<std::uint32_t>(m_Children.size());
        m_Entries[index].ChildCount = static_cast<std::uint32_t>(found.size());
        std::vector<std::string> paths;
        paths.reserve(found.size());
        for (Entry& child : found)
        {
            const auto childIndex = static_cast<std::uint32_t>(m_Entries.size());
            m_Children.push_back(childIndex);
            paths.push_back(prefix.empty() ? lowered(child.Name) : prefix + '\\' + lowered(child.Name));
            m_Paths.try_emplace(paths.back(), childIndex);
            m_Entries.push_back(std::move(child));
        }
        for (std::uint32_t i = 0; i < paths.size(); i++)
        {
            if (m_Entries[first + i].Directory && !readDirectory(first + i, paths[i], depth + 1))
            {
                return false;
            }
        }
        return true;
    }

    const Entry* FileSystem::find(std::string_view relative) const
    {
        const std::string key = keyOf(relative);
        if (key.empty())
        {
            return &m_Entries.front();
        }
        const auto found = m_Paths.find(key);
        return found != m_Paths.end() ? &m_Entries[found->second] : nullptr;
    }

    host::FileResult<std::size_t> FileSystem::read(const Entry& file, std::uint64_t offset, std::span<std::byte> buffer) const
    {
        if (file.Directory)
        {
            return std::unexpected(host::FileError::IsDirectory);
        }
        if (offset >= file.Size)
        {
            return 0;
        }
        const std::uint64_t length = std::min<std::uint64_t>(buffer.size(), file.Size - offset);
        return m_Image.read(m_Base + std::uint64_t(file.Sector) * SectorSize + offset, buffer.first(static_cast<std::size_t>(length)));
    }
}
