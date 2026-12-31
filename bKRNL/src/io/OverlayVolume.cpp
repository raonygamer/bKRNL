#include <bkrnl/io/OverlayVolume.hpp>

#include <algorithm>
#include <cstring>
#include <format>
#include <utility>

namespace bkrnl
{
    namespace
    {
        /// The size of a disc's sectors, which allocations are rounded up to.
        constexpr std::uint64_t SectorSize = 0x800;

        /// Gives the status of what the host provides: read-only, its times the volume's.
        ///
        /// @param base The volume under it.
        /// @param file The file, or null for a directory.
        /// @return Its status.
        host::FileStatus StatusOf(const Volume& base, const ProvidedFile* file)
        {
            const auto root = base.Status({});
            const std::int64_t time = root ? root->LastWriteTime : 0;
            const std::uint64_t size = file ? file->GetContents().size() : 0;
            return { .Directory = !file, .ReadOnly = true, .Size = size, .AllocationSize = (size + SectorSize - 1) / SectorSize * SectorSize, .LastAccessTime = time, .LastWriteTime = time, .ChangeTime = time };
        }

        /// A provided file open on the volume. Writes and resizes fail as AccessDenied; Flush
        /// does nothing.
        class OverlayFile final : public VolumeFile
        {
        public:
            /// @param providedFile The file, which it keeps.
            /// @param fileStatus Its status.
            OverlayFile(std::shared_ptr<const ProvidedFile> providedFile, const host::FileStatus& fileStatus) :
                file(std::move(providedFile)),
                contents(file->GetContents()),
                status(fileStatus)
            {
            }

            host::FileResult<std::size_t> Read(std::uint64_t offset, std::span<std::byte> buffer) const override
            {
                if (offset >= contents.size())
                {
                    return 0;
                }
                const std::size_t start = static_cast<std::size_t>(offset);
                const std::size_t length = std::min(buffer.size(), contents.size() - start);
                std::memcpy(buffer.data(), contents.data() + start, length);
                return length;
            }

            host::FileResult<std::size_t> Write(std::uint64_t, std::span<const std::byte>) const override
            {
                return std::unexpected(host::FileError::AccessDenied);
            }

            host::FileResult<host::FileStatus> GetStatus() const override
            {
                return status;
            }

            host::FileResult<void> Resize(std::uint64_t) const override
            {
                return std::unexpected(host::FileError::AccessDenied);
            }

            host::FileResult<void> Flush() const override
            {
                return {};
            }

        private:
            std::shared_ptr<const ProvidedFile> file; ///< Keeps contents.
            std::span<const std::byte> contents;      ///< The file's bytes.
            host::FileStatus status;                  ///< Its status as it was opened.
        };
    }

    host::FileResult<host::FileStatus> OverlayVolume::Status(std::string_view relative) const
    {
        if (const auto file = files->Find(relative))
        {
            return StatusOf(*base, file.get());
        }
        auto status = base->Status(relative);
        if (!status && files->HasDirectory(relative))
        {
            return StatusOf(*base, nullptr);
        }
        return status;
    }

    host::FileResult<std::unique_ptr<VolumeFile>> OverlayVolume::Open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const
    {
        if (mode == host::OpenMode::New || write || truncate)
        {
            return std::unexpected(host::FileError::AccessDenied);
        }
        if (auto file = files->Find(relative))
        {
            const host::FileStatus status = StatusOf(*base, file.get());
            return std::make_unique<OverlayFile>(std::move(file), status);
        }
        auto opened = base->Open(relative, mode, write, truncate);
        if (!opened && opened.error() != host::FileError::IsDirectory && files->HasDirectory(relative))
        {
            return std::unexpected(host::FileError::IsDirectory);
        }
        return opened;
    }

    host::FileResult<void> OverlayVolume::MakeDirectory(std::string_view) const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    host::FileResult<std::vector<host::DirectoryEntry>> OverlayVolume::List(std::string_view relative) const
    {
        if (files->Find(relative))
        {
            return std::unexpected(host::FileError::NotDirectory);
        }
        auto entries = base->List(relative);
        const auto provided = files->List(relative);
        if (provided.empty())
        {
            return entries;
        }
        if (!entries)
        {
            entries.emplace();
        }
        for (const ProvidedFiles::Entry& entry : provided)
        {
            const auto held = std::ranges::find_if(*entries, [&entry](const host::DirectoryEntry& other)
            {
                return std::ranges::equal(entry.Name, other.Name, [](char a, char b)
                {
                    const auto lower = [](char c)
                    {
                        return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
                    };
                    return lower(a) == lower(b);
                });
            });
            if (held == entries->end())
            {
                entries->push_back({ entry.Name, StatusOf(*base, entry.File.get()) });
            }
            else if (entry.File)
            {
                held->Status = StatusOf(*base, entry.File.get());
            }
        }
        return entries;
    }

    host::FileResult<void> OverlayVolume::Remove(std::string_view) const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    host::FileResult<void> OverlayVolume::Rename(std::string_view, std::string_view, bool) const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    host::FileResult<host::VolumeSpace> OverlayVolume::GetSpace() const
    {
        return base->GetSpace();
    }

    host::FileResult<void> OverlayVolume::Format() const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    std::string OverlayVolume::Describe(std::string_view relative) const
    {
        return files->Find(relative) ? std::format("provided file: {}", relative) : base->Describe(relative);
    }
}
