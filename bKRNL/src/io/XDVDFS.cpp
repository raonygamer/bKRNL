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
        /// Where the volume descriptor is from the volume's start: its sector 32.
        constexpr std::uint64_t DescriptorOffset = 32 * SectorSize;
        /// The signature at the volume descriptor's start and at TrailingSignature.
        constexpr std::string_view Signature = "MICROSOFT*XBOX*MEDIA";
        /// Where the signature is repeated in the volume descriptor.
        constexpr std::size_t TrailingSignature = 0x7EC;
        /// Where the game's volume starts in an image: alone, or after the video partition
        /// of an XGD1, XGD2 or XGD3 disc.
        constexpr std::array<std::uint64_t, 4> VolumeOffsets{ 0, 0x18300000, 0xFD90000, 0x2080000 };
        /// The bytes of a directory entry before its name: left and right subtrees, in 4-byte
        /// units from the directory's start, the data's sector and size, attributes and name
        /// length.
        constexpr std::size_t EntryHeaderSize = 14;
        /// The attribute bit that marks an entry as a directory.
        constexpr std::uint8_t DirectoryAttribute = 0x10;
        /// The deepest directory a malformed image is read to.
        constexpr std::uint32_t MaxDepth = 64;
        /// The largest directory extent a malformed image is read to.
        constexpr std::uint64_t MaxDirectorySize = 16 << 20;

        /// Loads a value stored little-endian by copying its bytes, as the host is
        /// little-endian too.
        ///
        /// @tparam T The value's type.
        /// @param bytes The bytes to load from.
        /// @param offset Where the value is in @p bytes; it must lie in them whole.
        /// @return The value.
        template <typename T>
        T LoadLittle(std::span<const std::byte> bytes, std::size_t offset) noexcept
        {
            T value;
            std::memcpy(&value, bytes.data() + offset, sizeof(T));
            return value;
        }

        /// Reads a whole range of the image.
        ///
        /// @param image The open image.
        /// @param offset Where the range starts.
        /// @param buffer Where to put it; its size is the range's.
        /// @return Whether all of it was read: false at the image's end or on the host's error.
        bool ReadFully(const host::File& image, std::uint64_t offset, std::span<std::byte> buffer)
        {
            const auto read = image.Read(offset, buffer);
            return read && *read == buffer.size();
        }

        /// Makes a path a key of FileSystem::paths.
        ///
        /// @param relative The path, '\'- or '/'-separated.
        /// @return It lower-cased, '\'-separated, without empty components.
        std::string KeyOf(std::string_view relative)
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
                    key += Lowered(relative.substr(start, end - start));
                }
                start = end + 1;
            }
            return key;
        }
    }

    std::string Lowered(std::string_view text)
    {
        std::string result(text);
        std::ranges::transform(result, result.begin(), [](unsigned char c)
        {
            return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        });
        return result;
    }

    bjit::Result<std::unique_ptr<FileSystem>> FileSystem::Mount(const std::filesystem::path& path)
    {
        auto image = host::File::Open(path, host::OpenMode::Existing, false, false);
        if (!image)
        {
            return bjit::Fail(bjit::ErrorCode::FileNotReadable, std::format("cannot open the disc image {}", path.string()));
        }
        const auto status = image->GetStatus();
        if (!status)
        {
            return bjit::Fail(bjit::ErrorCode::FileNotReadable, std::format("cannot read the disc image {}", path.string()));
        }
        std::array<std::byte, SectorSize> descriptor;
        for (const std::uint64_t base : VolumeOffsets)
        {
            if (base + DescriptorOffset + SectorSize > status->Size || !ReadFully(*image, base + DescriptorOffset, descriptor))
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
            fileSystem->capacity = status->Size - base;
            fileSystem->creationTime = LoadLittle<std::int64_t>(descriptor, 0x1C);
            fileSystem->entries.push_back({ .Name = {}, .Sector = LoadLittle<std::uint32_t>(descriptor, 0x14), .Size = LoadLittle<std::uint32_t>(descriptor, 0x18), .Directory = true });
            if (!fileSystem->ReadDirectory(0, {}, 0))
            {
                return bjit::Fail(bjit::ErrorCode::InvalidImage, std::format("the disc image {} has a malformed directory", path.string()));
            }
            return fileSystem;
        }
        return bjit::Fail(bjit::ErrorCode::InvalidImage, std::format("{} is not an Xbox disc image", path.string()));
    }

    bool FileSystem::ReadDirectory(std::uint32_t index, const std::string& prefix, std::uint32_t depth)
    {
        if (depth > MaxDepth)
        {
            return false;
        }
        const Entry directory = entries[index];
        std::vector<Entry> found;
        if (directory.Size != 0)
        {
            if (directory.Size > MaxDirectorySize)
            {
                return false;
            }
            std::vector<std::byte> extent(directory.Size);
            if (!ReadFully(image, base + std::uint64_t(directory.Sector) * SectorSize, extent))
            {
                return false;
            }
            // The entries form a binary tree from the first, sorted by name; in order, they are
            // the directory's listing. A directory without entries is padding.
            const auto header = [&](std::size_t offset) -> bool
            {
                if (offset + EntryHeaderSize > extent.size() || LoadLittle<std::uint16_t>(extent, offset) == 0xFFFF)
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
                    const std::uint16_t left = LoadLittle<std::uint16_t>(extent, *node);
                    node = left != 0 ? std::optional<std::size_t>(std::size_t(left) * 4) : std::nullopt;
                }
                const std::size_t offset = pending.back();
                pending.pop_back();
                const auto nameLength = std::to_integer<std::uint8_t>(extent[offset + 13]);
                found.push_back({
                    .Name = std::string(reinterpret_cast<const char*>(extent.data() + offset + EntryHeaderSize), nameLength),
                    .Sector = LoadLittle<std::uint32_t>(extent, offset + 4),
                    .Size = LoadLittle<std::uint32_t>(extent, offset + 8),
                    .Directory = (std::to_integer<std::uint8_t>(extent[offset + 12]) & DirectoryAttribute) != 0,
                });
                const std::uint16_t right = LoadLittle<std::uint16_t>(extent, offset + 2);
                node = right != 0 ? std::optional<std::size_t>(std::size_t(right) * 4) : std::nullopt;
            }
        }
        const auto first = static_cast<std::uint32_t>(entries.size());
        entries[index].FirstChild = static_cast<std::uint32_t>(children.size());
        entries[index].ChildCount = static_cast<std::uint32_t>(found.size());
        std::vector<std::string> childPaths;
        childPaths.reserve(found.size());
        for (Entry& child : found)
        {
            const auto childIndex = static_cast<std::uint32_t>(entries.size());
            children.push_back(childIndex);
            childPaths.push_back(prefix.empty() ? Lowered(child.Name) : prefix + '\\' + Lowered(child.Name));
            paths.try_emplace(childPaths.back(), childIndex);
            entries.push_back(std::move(child));
        }
        for (std::uint32_t i = 0; i < childPaths.size(); i++)
        {
            if (entries[first + i].Directory && !ReadDirectory(first + i, childPaths[i], depth + 1))
            {
                return false;
            }
        }
        return true;
    }

    const Entry* FileSystem::Find(std::string_view relative) const
    {
        const std::string key = KeyOf(relative);
        if (key.empty())
        {
            return &entries.front();
        }
        const auto found = paths.find(key);
        return found != paths.end() ? &entries[found->second] : nullptr;
    }

    host::FileResult<std::size_t> FileSystem::Read(const Entry& file, std::uint64_t offset, std::span<std::byte> buffer) const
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
        return image.Read(base + std::uint64_t(file.Sector) * SectorSize + offset, buffer.first(static_cast<std::size_t>(length)));
    }
}
