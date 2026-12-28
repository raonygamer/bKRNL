#include <bkrnl/host/HostFile.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace bkrnl::host
{
    namespace
    {
        /// Maps a Win32 error code to the FileError it means.
        ///
        /// @param error The Win32 error code.
        /// @return The FileError, Other for an error with no counterpart.
        FileError ErrorOf(DWORD error) noexcept
        {
            switch (error)
            {
            case ERROR_FILE_NOT_FOUND:
                return FileError::NotFound;
            case ERROR_PATH_NOT_FOUND:
            case ERROR_INVALID_NAME:
                return FileError::PathNotFound;
            case ERROR_FILE_EXISTS:
            case ERROR_ALREADY_EXISTS:
                return FileError::Exists;
            case ERROR_ACCESS_DENIED:
            case ERROR_SHARING_VIOLATION:
            case ERROR_LOCK_VIOLATION:
            case ERROR_WRITE_PROTECT:
                return FileError::AccessDenied;
            case ERROR_DIRECTORY:
                return FileError::NotDirectory;
            case ERROR_DIR_NOT_EMPTY:
                return FileError::NotEmpty;
            case ERROR_DISK_FULL:
            case ERROR_HANDLE_DISK_FULL:
                return FileError::DiskFull;
            default:
                return FileError::Other;
            }
        }

        /// @return The failure GetLastError reports, ready to return as a FileResult.
        std::unexpected<FileError> LastFailure() noexcept
        {
            return std::unexpected(ErrorOf(GetLastError()));
        }

        /// Unwraps a File's native handle on Windows.
        ///
        /// @param handle The File's native handle.
        /// @return The HANDLE it holds.
        HANDLE HandleOf(std::intptr_t handle) noexcept
        {
            return reinterpret_cast<HANDLE>(handle);
        }

        /// Converts a Windows file time to the kernel's, which counts the same way, in 100 ns
        /// units since 1601.
        ///
        /// @param time The Windows file time.
        /// @return The same time as one number.
        std::int64_t TimeOf(const FILETIME& time) noexcept
        {
            return static_cast<std::int64_t>(std::uint64_t{ time.dwHighDateTime } << 32 | time.dwLowDateTime);
        }

        /// Every sharing mode, so that the title can rename and delete open files, as an
        /// Xbox file system lets it.
        constexpr DWORD Sharing = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

        /// Reads what Windows reports about an open file or directory.
        ///
        /// @param handle The open handle.
        /// @return Its status, or the host's error.
        FileResult<FileStatus> StatusOfHandle(HANDLE handle)
        {
            FILE_BASIC_INFO basic;
            FILE_STANDARD_INFO standard;
            if (!GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof(basic)) || !GetFileInformationByHandleEx(handle, FileStandardInfo, &standard, sizeof(standard)))
            {
                return LastFailure();
            }
            return FileStatus{
                .Directory = standard.Directory != FALSE,
                .ReadOnly = (basic.FileAttributes & FILE_ATTRIBUTE_READONLY) != 0,
                .Size = standard.Directory ? 0 : static_cast<std::uint64_t>(standard.EndOfFile.QuadPart),
                .AllocationSize = static_cast<std::uint64_t>(standard.AllocationSize.QuadPart),
                .LastAccessTime = basic.LastAccessTime.QuadPart,
                .LastWriteTime = basic.LastWriteTime.QuadPart,
                .ChangeTime = basic.ChangeTime.QuadPart,
            };
        }

        /// Makes a request at an offset, which leaves the handle's own position alone, so
        /// that requests at different offsets do not disturb each other.
        ///
        /// @param offset Where in the file the request starts.
        /// @return The OVERLAPPED to pass to ReadFile or WriteFile.
        OVERLAPPED At(std::uint64_t offset) noexcept
        {
            OVERLAPPED overlapped{};
            overlapped.Offset = static_cast<DWORD>(offset);
            overlapped.OffsetHigh = static_cast<DWORD>(offset >> 32);
            return overlapped;
        }

        /// The most bytes one ReadFile or WriteFile call takes; larger requests are split.
        constexpr std::size_t MaxTransfer = std::numeric_limits<DWORD>::max();
        /// The native handle of a File that holds none, once moved from.
        const std::intptr_t NoHandle = reinterpret_cast<std::intptr_t>(INVALID_HANDLE_VALUE);
    }

    FileResult<File> File::Open(const std::filesystem::path& path, OpenMode mode, bool write, bool truncate)
    {
        DWORD disposition = OPEN_EXISTING;
        switch (mode)
        {
        case OpenMode::Existing:
            disposition = truncate ? TRUNCATE_EXISTING : OPEN_EXISTING;
            break;
        case OpenMode::New:
            disposition = CREATE_NEW;
            break;
        case OpenMode::Always:
            disposition = truncate ? CREATE_ALWAYS : OPEN_ALWAYS;
            break;
        }
        const DWORD access = GENERIC_READ | (write || truncate ? GENERIC_WRITE : 0);
        const HANDLE handle = CreateFileW(path.c_str(), access, Sharing, nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
        {
            const DWORD error = GetLastError();
            // Opening a directory as a file fails as access denied.
            const DWORD attributes = GetFileAttributesW(path.c_str());
            if (error == ERROR_ACCESS_DENIED && attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY))
            {
                return std::unexpected(FileError::IsDirectory);
            }
            return std::unexpected(ErrorOf(error));
        }
        return File(reinterpret_cast<std::intptr_t>(handle));
    }

    File::File(File&& other) noexcept :
        handle(std::exchange(other.handle, NoHandle))
    {
    }

    File& File::operator=(File&& other) noexcept
    {
        if (this != &other)
        {
            if (handle != NoHandle)
            {
                CloseHandle(HandleOf(handle));
            }
            handle = std::exchange(other.handle, NoHandle);
        }
        return *this;
    }

    File::~File()
    {
        if (handle != NoHandle)
        {
            CloseHandle(HandleOf(handle));
        }
    }

    FileResult<std::size_t> File::Read(std::uint64_t offset, std::span<std::byte> buffer) const
    {
        std::size_t done = 0;
        while (done < buffer.size())
        {
            OVERLAPPED overlapped = At(offset + done);
            DWORD count = 0;
            const std::span<std::byte> rest = buffer.subspan(done, std::min(buffer.size() - done, MaxTransfer));
            if (!ReadFile(HandleOf(handle), rest.data(), static_cast<DWORD>(rest.size()), &count, &overlapped))
            {
                const DWORD error = GetLastError();
                if (error == ERROR_HANDLE_EOF)
                {
                    break;
                }
                return std::unexpected(ErrorOf(error));
            }
            if (count == 0)
            {
                break;
            }
            done += count;
        }
        return done;
    }

    FileResult<std::size_t> File::Write(std::uint64_t offset, std::span<const std::byte> data) const
    {
        std::size_t done = 0;
        while (done < data.size())
        {
            OVERLAPPED overlapped = At(offset + done);
            DWORD count = 0;
            if (!WriteFile(HandleOf(handle), data.data() + done, static_cast<DWORD>(std::min(data.size() - done, MaxTransfer)), &count, &overlapped))
            {
                return LastFailure();
            }
            done += count;
        }
        return done;
    }

    FileResult<FileStatus> File::GetStatus() const
    {
        return StatusOfHandle(HandleOf(handle));
    }

    FileResult<void> File::Resize(std::uint64_t size) const
    {
        FILE_END_OF_FILE_INFO end{};
        end.EndOfFile.QuadPart = static_cast<LONGLONG>(size);
        if (!SetFileInformationByHandle(HandleOf(handle), FileEndOfFileInfo, &end, sizeof(end)))
        {
            return LastFailure();
        }
        return {};
    }

    FileResult<void> File::Flush() const
    {
        if (!FlushFileBuffers(HandleOf(handle)))
        {
            return LastFailure();
        }
        return {};
    }

    FileResult<FileStatus> StatusOf(const std::filesystem::path& path)
    {
        // Attributes only, for directories too, which backup semantics let it open.
        const HANDLE handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, Sharing, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
        {
            return LastFailure();
        }
        auto status = StatusOfHandle(handle);
        CloseHandle(handle);
        return status;
    }

    FileResult<std::vector<DirectoryEntry>> ListDirectory(const std::filesystem::path& path)
    {
        WIN32_FIND_DATAW found;
        const HANDLE search = FindFirstFileExW((path / L"*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (search == INVALID_HANDLE_VALUE)
        {
            return LastFailure();
        }
        std::vector<DirectoryEntry> entries;
        do
        {
            const std::wstring_view name = found.cFileName;
            if (name == L"." || name == L"..")
            {
                continue;
            }
            const bool directory = (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const std::uint64_t size = directory ? 0 : std::uint64_t{ found.nFileSizeHigh } << 32 | found.nFileSizeLow;
            const std::u8string utf8 = std::filesystem::path(name).u8string();
            entries.push_back(DirectoryEntry{
                std::string(utf8.begin(), utf8.end()),
                FileStatus{
                    .Directory = directory,
                    .ReadOnly = (found.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0,
                    .Size = size,
                    .AllocationSize = size,
                    .LastAccessTime = TimeOf(found.ftLastAccessTime),
                    .LastWriteTime = TimeOf(found.ftLastWriteTime),
                    // A search does not report the change time.
                    .ChangeTime = TimeOf(found.ftLastWriteTime),
                },
            });
        }
        while (FindNextFileW(search, &found));
        const DWORD error = GetLastError();
        FindClose(search);
        if (error != ERROR_NO_MORE_FILES)
        {
            return std::unexpected(ErrorOf(error));
        }
        return entries;
    }

    FileResult<void> MakeDirectory(const std::filesystem::path& path)
    {
        if (!CreateDirectoryW(path.c_str(), nullptr))
        {
            return LastFailure();
        }
        return {};
    }

    FileResult<void> Remove(const std::filesystem::path& path)
    {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES)
        {
            return LastFailure();
        }
        const BOOL removed = (attributes & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(path.c_str()) : DeleteFileW(path.c_str());
        if (!removed)
        {
            return LastFailure();
        }
        return {};
    }

    FileResult<void> Rename(const std::filesystem::path& from, const std::filesystem::path& to, bool replace)
    {
        if (!MoveFileExW(from.c_str(), to.c_str(), replace ? MOVEFILE_REPLACE_EXISTING : 0))
        {
            return LastFailure();
        }
        return {};
    }

    FileResult<VolumeSpace> GetVolumeSpace(const std::filesystem::path& path)
    {
        ULARGE_INTEGER available;
        ULARGE_INTEGER capacity;
        if (!GetDiskFreeSpaceExW(path.c_str(), &available, &capacity, nullptr))
        {
            return LastFailure();
        }
        return VolumeSpace{ capacity.QuadPart, available.QuadPart };
    }

    std::filesystem::path Resolve(const std::filesystem::path& root, std::string_view relative)
    {
        // Windows file systems match names without regard to case already.
        std::filesystem::path path = root;
        for (std::size_t start = 0; start < relative.size();)
        {
            const std::size_t end = std::min(relative.find('\\', start), relative.size());
            if (end > start)
            {
                path /= relative.substr(start, end - start);
            }
            start = end + 1;
        }
        return path;
    }
}
