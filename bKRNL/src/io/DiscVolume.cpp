#include <bkrnl/io/DiscVolume.hpp>

#include "io/XDVDFS.hpp"

#include <format>

namespace bkrnl
{
    namespace
    {
        /// Gives a disc entry's status: read-only, its times the volume's.
        ///
        /// @param fileSystem The disc's file system.
        /// @param entry The entry.
        /// @return Its status; a directory's size and allocation are zero, a file's allocation
        ///         is its size rounded up to whole sectors.
        host::FileStatus StatusOf(const xdvdfs::FileSystem& fileSystem, const xdvdfs::Entry& entry) noexcept
        {
            const std::int64_t time = fileSystem.GetCreationTime();
            const std::uint64_t allocation = (entry.Size + xdvdfs::SectorSize - 1) / xdvdfs::SectorSize * xdvdfs::SectorSize;
            return { .Directory = entry.Directory, .ReadOnly = true, .Size = entry.Directory ? 0 : entry.Size, .AllocationSize = entry.Directory ? 0 : allocation, .LastAccessTime = time, .LastWriteTime = time, .ChangeTime = time };
        }

        /// A file open on a DiscVolume, read where it lies in the image. Writes and resizes
        /// fail as AccessDenied; Flush does nothing.
        class DiscFile final : public VolumeFile
        {
        public:
            /// Opens a file of an image.
            ///
            /// @param discImage The image, which the file keeps open.
            /// @param fileEntry The file's entry in the image's file system.
            DiscFile(std::shared_ptr<const DiscImage> discImage, const xdvdfs::Entry& fileEntry) noexcept :
                image(std::move(discImage)),
                entry(fileEntry)
            {
            }

            host::FileResult<std::size_t> Read(std::uint64_t offset, std::span<std::byte> buffer) const override
            {
                return image->GetFileSystem().Read(entry, offset, buffer);
            }

            host::FileResult<std::size_t> Write(std::uint64_t, std::span<const std::byte>) const override
            {
                return std::unexpected(host::FileError::AccessDenied);
            }

            host::FileResult<host::FileStatus> GetStatus() const override
            {
                return StatusOf(image->GetFileSystem(), entry);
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
            std::shared_ptr<const DiscImage> image; ///< Keeps the entry's image open.
            const xdvdfs::Entry& entry;             ///< The file's entry, which the image holds.
        };
    }

    host::FileResult<host::FileStatus> DiscVolume::Status(std::string_view relative) const
    {
        const xdvdfs::FileSystem& fileSystem = image->GetFileSystem();
        const xdvdfs::Entry* const entry = fileSystem.Find(relative);
        if (!entry)
        {
            const xdvdfs::Entry* const parent = fileSystem.Find(ParentOf(relative));
            return std::unexpected(parent && parent->Directory ? host::FileError::NotFound : host::FileError::PathNotFound);
        }
        return StatusOf(fileSystem, *entry);
    }

    host::FileResult<std::unique_ptr<VolumeFile>> DiscVolume::Open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const
    {
        if (mode == host::OpenMode::New || write || truncate)
        {
            return std::unexpected(host::FileError::AccessDenied);
        }
        const xdvdfs::Entry* const entry = image->GetFileSystem().Find(relative);
        if (!entry)
        {
            return std::unexpected(host::FileError::NotFound);
        }
        if (entry->Directory)
        {
            return std::unexpected(host::FileError::IsDirectory);
        }
        return std::make_unique<DiscFile>(image, *entry);
    }

    host::FileResult<void> DiscVolume::MakeDirectory(std::string_view) const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    host::FileResult<std::vector<host::DirectoryEntry>> DiscVolume::List(std::string_view relative) const
    {
        const xdvdfs::FileSystem& fileSystem = image->GetFileSystem();
        const xdvdfs::Entry* const directory = fileSystem.Find(relative);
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
        for (const std::uint32_t child : fileSystem.Children(*directory))
        {
            const xdvdfs::Entry& entry = fileSystem.EntryAt(child);
            entries.push_back({ entry.Name, StatusOf(fileSystem, entry) });
        }
        return entries;
    }

    host::FileResult<void> DiscVolume::Remove(std::string_view) const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    host::FileResult<void> DiscVolume::Rename(std::string_view, std::string_view, bool) const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    host::FileResult<host::VolumeSpace> DiscVolume::GetSpace() const
    {
        return host::VolumeSpace{ image->GetFileSystem().GetCapacity(), 0 };
    }

    host::FileResult<void> DiscVolume::Format() const
    {
        return std::unexpected(host::FileError::AccessDenied);
    }

    std::string DiscVolume::Describe(std::string_view relative) const
    {
        return std::format("disc image: {}", relative);
    }
}
