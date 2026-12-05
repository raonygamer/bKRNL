#include "io/DiscVolume.hpp"

#include "io/XDVDFS.hpp"

#include <format>

namespace bkrnl
{
    namespace
    {
        host::FileStatus statusOf(const xdvdfs::FileSystem& fileSystem, const xdvdfs::Entry& entry) noexcept
        {
            const std::int64_t time = fileSystem.creationTime();
            const std::uint64_t allocation = (entry.Size + xdvdfs::SectorSize - 1) / xdvdfs::SectorSize * xdvdfs::SectorSize;
            return { .Directory = entry.Directory, .ReadOnly = true, .Size = entry.Directory ? 0 : entry.Size, .AllocationSize = entry.Directory ? 0 : allocation, .LastAccessTime = time, .LastWriteTime = time, .ChangeTime = time };
        }

        class DiscFile final : public VolumeFile
        {
        public:
            DiscFile(std::shared_ptr<const DiscImage> image, const xdvdfs::Entry& entry) noexcept :
                m_Image(std::move(image)),
                m_Entry(entry)
            {
            }

            host::FileResult<std::size_t> read(std::uint64_t offset, std::span<std::byte> buffer) const override
            {
                return m_Image->fileSystem().read(m_Entry, offset, buffer);
            }

            host::FileResult<std::size_t> write(std::uint64_t, std::span<const std::byte>) const override
            {
                return std::unexpected(host::FileError::AccessDenied);
            }

            host::FileResult<host::FileStatus> status() const override
            {
                return statusOf(m_Image->fileSystem(), m_Entry);
            }

            host::FileResult<void> resize(std::uint64_t) const override
            {
                return std::unexpected(host::FileError::AccessDenied);
            }

            host::FileResult<void> flush() const override
            {
                return {};
            }

        private:
            // Keeps the entry's image open.
            std::shared_ptr<const DiscImage> m_Image;
            const xdvdfs::Entry& m_Entry;
        };
    }

    host::FileResult<host::FileStatus> DiscVolume::status(std::string_view relative) const
    {
        const xdvdfs::FileSystem& fileSystem = m_Image->fileSystem();
        const xdvdfs::Entry* const entry = fileSystem.find(relative);
        if (!entry)
        {
            const xdvdfs::Entry* const parent = fileSystem.find(parentOf(relative));
            return std::unexpected(parent && parent->Directory ? host::FileError::NotFound : host::FileError::PathNotFound);
        }
        return statusOf(fileSystem, *entry);
    }

    host::FileResult<std::unique_ptr<VolumeFile>> DiscVolume::open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const
    {
        if (mode == host::OpenMode::New || write || truncate)
        {
            return std::unexpected(host::FileError::AccessDenied);
        }
        const xdvdfs::Entry* const entry = m_Image->fileSystem().find(relative);
        if (!entry)
        {
            return std::unexpected(host::FileError::NotFound);
        }
        if (entry->Directory)
        {
            return std::unexpected(host::FileError::IsDirectory);
        }
        return std::make_unique<DiscFile>(m_Image, *entry);
    }

    host::FileResult<void> DiscVolume::createDirectory(std::string_view) const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    host::FileResult<std::vector<host::DirectoryEntry>> DiscVolume::list(std::string_view relative) const
    {
        const xdvdfs::FileSystem& fileSystem = m_Image->fileSystem();
        const xdvdfs::Entry* const directory = fileSystem.find(relative);
        if (!directory)
        {
            return std::unexpected(host::FileError::NotFound);
        }
        if (!directory->Directory)
        {
            return std::unexpected(host::FileError::NotDirectory);
        }
        std::vector<host::DirectoryEntry> entries;
        entries.reserve(directory->ChildCount);
        for (const std::uint32_t child : fileSystem.children(*directory))
        {
            const xdvdfs::Entry& entry = fileSystem.entry(child);
            entries.push_back({ entry.Name, statusOf(fileSystem, entry) });
        }
        return entries;
    }

    host::FileResult<void> DiscVolume::remove(std::string_view) const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    host::FileResult<void> DiscVolume::rename(std::string_view, std::string_view, bool) const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    host::FileResult<host::VolumeSpace> DiscVolume::space() const
    {
        return host::VolumeSpace{ m_Image->fileSystem().capacity(), 0 };
    }

    host::FileResult<void> DiscVolume::format() const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    std::string DiscVolume::describe(std::string_view relative) const
    {
        return std::format("disc image: {}", relative);
    }
}
