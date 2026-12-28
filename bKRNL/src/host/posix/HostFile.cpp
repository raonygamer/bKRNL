#include <bkrnl/host/HostFile.hpp>

#include "time/Clock.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <utility>

namespace bkrnl::host
{
    namespace
    {
        /// Maps an errno value to the FileError it means.
        ///
        /// @param error The errno value.
        /// @return The FileError, Other for an error with no counterpart.
        FileError ErrorOf(int error) noexcept
        {
            switch (error)
            {
            case ENOENT:
                return FileError::NotFound;
            case ENOTDIR:
                return FileError::NotDirectory;
            case EEXIST:
                return FileError::Exists;
            case EACCES:
            case EPERM:
            case EROFS:
                return FileError::AccessDenied;
            case EISDIR:
                return FileError::IsDirectory;
            case ENOTEMPTY:
                return FileError::NotEmpty;
            case ENOSPC:
            case EDQUOT:
                return FileError::DiskFull;
            default:
                return FileError::Other;
            }
        }

        /// @return The failure errno reports, ready to return as a FileResult.
        std::unexpected<FileError> LastFailure() noexcept
        {
            return std::unexpected(ErrorOf(errno));
        }

        /// Converts a POSIX time to the kernel's.
        ///
        /// @param time Time since 1970.
        /// @return The same time in 100 ns units since 1601.
        std::int64_t TimeOf(const timespec& time) noexcept
        {
            return std::int64_t(time.tv_sec) * 10000000 + time.tv_nsec / 100 + clock::UnixEpochOffset;
        }

        /// Converts what stat reports to a FileStatus.
        ///
        /// @param info What stat, fstat or fstatat filled in.
        /// @return The status; a file the owner may not write is read-only.
        FileStatus StatusFrom(const struct stat& info) noexcept
        {
            return FileStatus{
                .Directory = S_ISDIR(info.st_mode),
                .ReadOnly = (info.st_mode & S_IWUSR) == 0,
                .Size = S_ISDIR(info.st_mode) ? 0 : static_cast<std::uint64_t>(info.st_size),
                .AllocationSize = static_cast<std::uint64_t>(info.st_blocks) * 512,
                .LastAccessTime = TimeOf(info.st_atim),
                .LastWriteTime = TimeOf(info.st_mtim),
                .ChangeTime = TimeOf(info.st_ctim),
            };
        }

        /// Unwraps a File's native handle on Linux.
        ///
        /// @param handle The File's native handle.
        /// @return The file descriptor it holds.
        int Descriptor(std::intptr_t handle) noexcept
        {
            return static_cast<int>(handle);
        }
    }

    FileResult<File> File::Open(const std::filesystem::path& path, OpenMode mode, bool write, bool truncate)
    {
        int flags = (write ? O_RDWR : O_RDONLY) | O_CLOEXEC;
        if (mode == OpenMode::New)
        {
            flags |= O_CREAT | O_EXCL;
        }
        else if (mode == OpenMode::Always)
        {
            flags |= O_CREAT;
        }
        if (truncate)
        {
            flags |= O_TRUNC;
        }
        const int fd = ::open(path.c_str(), flags, 0644);
        if (fd < 0)
        {
            return LastFailure();
        }
        struct stat info;
        if (::fstat(fd, &info) == 0 && S_ISDIR(info.st_mode))
        {
            ::close(fd);
            return std::unexpected(FileError::IsDirectory);
        }
        return File(fd);
    }

    File::File(File&& other) noexcept :
        handle(std::exchange(other.handle, -1))
    {
    }

    File& File::operator=(File&& other) noexcept
    {
        if (this != &other)
        {
            if (handle >= 0)
            {
                ::close(Descriptor(handle));
            }
            handle = std::exchange(other.handle, -1);
        }
        return *this;
    }

    File::~File()
    {
        if (handle >= 0)
        {
            ::close(Descriptor(handle));
        }
    }

    FileResult<std::size_t> File::Read(std::uint64_t offset, std::span<std::byte> buffer) const
    {
        std::size_t done = 0;
        while (done < buffer.size())
        {
            const ssize_t count = ::pread(Descriptor(handle), buffer.data() + done, buffer.size() - done, static_cast<off_t>(offset + done));
            if (count < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }
                return LastFailure();
            }
            if (count == 0)
            {
                break;
            }
            done += static_cast<std::size_t>(count);
        }
        return done;
    }

    FileResult<std::size_t> File::Write(std::uint64_t offset, std::span<const std::byte> data) const
    {
        std::size_t done = 0;
        while (done < data.size())
        {
            const ssize_t count = ::pwrite(Descriptor(handle), data.data() + done, data.size() - done, static_cast<off_t>(offset + done));
            if (count < 0)
            {
                if (errno == EINTR)
                {
                    continue;
                }
                return LastFailure();
            }
            done += static_cast<std::size_t>(count);
        }
        return done;
    }

    FileResult<FileStatus> File::GetStatus() const
    {
        struct stat info;
        if (::fstat(Descriptor(handle), &info) != 0)
        {
            return LastFailure();
        }
        return StatusFrom(info);
    }

    FileResult<void> File::Resize(std::uint64_t size) const
    {
        if (::ftruncate(Descriptor(handle), static_cast<off_t>(size)) != 0)
        {
            return LastFailure();
        }
        return {};
    }

    FileResult<void> File::Flush() const
    {
        if (::fdatasync(Descriptor(handle)) != 0)
        {
            return LastFailure();
        }
        return {};
    }

    FileResult<FileStatus> StatusOf(const std::filesystem::path& path)
    {
        struct stat info;
        if (::stat(path.c_str(), &info) != 0)
        {
            return LastFailure();
        }
        return StatusFrom(info);
    }

    FileResult<std::vector<DirectoryEntry>> ListDirectory(const std::filesystem::path& path)
    {
        DIR* const directory = ::opendir(path.c_str());
        if (!directory)
        {
            return LastFailure();
        }
        const int fd = ::dirfd(directory);
        std::vector<DirectoryEntry> entries;
        while (const dirent* entry = ::readdir(directory))
        {
            const std::string_view name = entry->d_name;
            if (name == "." || name == "..")
            {
                continue;
            }
            struct stat info;
            if (::fstatat(fd, entry->d_name, &info, 0) != 0)
            {
                continue;
            }
            entries.push_back(DirectoryEntry{ std::string(name), StatusFrom(info) });
        }
        ::closedir(directory);
        return entries;
    }

    FileResult<void> MakeDirectory(const std::filesystem::path& path)
    {
        if (::mkdir(path.c_str(), 0755) != 0)
        {
            return LastFailure();
        }
        return {};
    }

    FileResult<void> Remove(const std::filesystem::path& path)
    {
        if (::unlink(path.c_str()) == 0)
        {
            return {};
        }
        if (errno == EISDIR || errno == EPERM)
        {
            if (::rmdir(path.c_str()) == 0)
            {
                return {};
            }
        }
        return LastFailure();
    }

    FileResult<void> Rename(const std::filesystem::path& from, const std::filesystem::path& to, bool replace)
    {
        if (::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), replace ? 0 : RENAME_NOREPLACE) != 0)
        {
            return LastFailure();
        }
        return {};
    }

    FileResult<VolumeSpace> GetVolumeSpace(const std::filesystem::path& path)
    {
        struct statvfs info;
        if (::statvfs(path.c_str(), &info) != 0)
        {
            return LastFailure();
        }
        return VolumeSpace{ std::uint64_t(info.f_blocks) * info.f_frsize, std::uint64_t(info.f_bavail) * info.f_frsize };
    }

    std::filesystem::path Resolve(const std::filesystem::path& root, std::string_view relative)
    {
        std::filesystem::path path = root;
        bool exists = true;
        while (!relative.empty())
        {
            const std::size_t separator = relative.find('\\');
            const std::string_view component = relative.substr(0, separator);
            relative = separator == std::string_view::npos ? std::string_view() : relative.substr(separator + 1);
            if (component.empty())
            {
                continue;
            }
            std::filesystem::path next = path / component;
            struct stat info;
            if (exists && ::lstat(next.c_str(), &info) != 0)
            {
                // Not there as spelled: look for it under another case.
                exists = false;
                if (DIR* const directory = ::opendir(path.c_str()))
                {
                    while (const dirent* entry = ::readdir(directory))
                    {
                        if (std::strlen(entry->d_name) == component.size() && ::strncasecmp(entry->d_name, component.data(), component.size()) == 0)
                        {
                            next = path / entry->d_name;
                            exists = true;
                            break;
                        }
                    }
                    ::closedir(directory);
                }
            }
            path = std::move(next);
        }
        return path;
    }
}
