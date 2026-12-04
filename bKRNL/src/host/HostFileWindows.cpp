#include "host/HostFile.hpp"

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
        FileError errorOf(DWORD error) noexcept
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

        std::unexpected<FileError> lastError() noexcept
        {
            return std::unexpected(errorOf(GetLastError()));
        }

        HANDLE handleOf(std::intptr_t handle) noexcept
        {
            return reinterpret_cast<HANDLE>(handle);
        }

        // Windows counts file times as the kernel does, in 100 ns units since 1601.
        std::int64_t timeOf(const FILETIME& time) noexcept
        {
            return static_cast<std::int64_t>(std::uint64_t{ time.dwHighDateTime } << 32 | time.dwLowDateTime);
        }

        // Every sharing mode, so that the title can rename and delete open files, as an
        // Xbox file system lets it.
        constexpr DWORD s_Sharing = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

        FileResult<FileStatus> statusOfHandle(HANDLE handle)
        {
            FILE_BASIC_INFO basic;
            FILE_STANDARD_INFO standard;
            if (!GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof(basic)) || !GetFileInformationByHandleEx(handle, FileStandardInfo, &standard, sizeof(standard)))
            {
                return lastError();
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

        // A request at offset, which leaves the handle's own position alone, so that
        // requests at different offsets do not disturb each other.
        OVERLAPPED at(std::uint64_t offset) noexcept
        {
            OVERLAPPED overlapped{};
            overlapped.Offset = static_cast<DWORD>(offset);
            overlapped.OffsetHigh = static_cast<DWORD>(offset >> 32);
            return overlapped;
        }

        // Writes each page of buffer once, from user mode, with the value it holds: where a
        // page is read-only for write tracking, the write faults, and the page becomes
        // writable. The read about to fill buffer makes the values irrelevant.
        void touchPages(std::span<std::byte> buffer) noexcept
        {
            constexpr std::size_t pageSize = 0x1000;
            const auto start = reinterpret_cast<std::uintptr_t>(buffer.data());
            for (std::uintptr_t page = start & ~(pageSize - 1); page < start + buffer.size(); page += pageSize)
            {
                // Only pages that can be written once made writable: others stay as they
                // are, and the read fails again.
                MEMORY_BASIC_INFORMATION information;
                if (VirtualQuery(reinterpret_cast<void*>(page), &information, sizeof(information)) && information.State == MEM_COMMIT && information.Protect == PAGE_READONLY)
                {
                    auto* byte = reinterpret_cast<volatile std::byte*>(std::max(page, start));
                    *byte = *byte;
                }
            }
        }

        constexpr std::size_t s_MaxTransfer = std::numeric_limits<DWORD>::max();
        const std::intptr_t s_NoHandle = reinterpret_cast<std::intptr_t>(INVALID_HANDLE_VALUE);
    }

    FileResult<File> File::open(const std::filesystem::path& path, OpenMode mode, bool write, bool truncate)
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
        const HANDLE handle = CreateFileW(path.c_str(), access, s_Sharing, nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
        {
            const DWORD error = GetLastError();
            // Opening a directory as a file fails as access denied.
            const DWORD attributes = GetFileAttributesW(path.c_str());
            if (error == ERROR_ACCESS_DENIED && attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY))
            {
                return std::unexpected(FileError::IsDirectory);
            }
            return std::unexpected(errorOf(error));
        }
        return File(reinterpret_cast<std::intptr_t>(handle));
    }

    File::File(File&& other) noexcept :
        m_Handle(std::exchange(other.m_Handle, s_NoHandle))
    {
    }

    File& File::operator=(File&& other) noexcept
    {
        if (this != &other)
        {
            if (m_Handle != s_NoHandle)
            {
                CloseHandle(handleOf(m_Handle));
            }
            m_Handle = std::exchange(other.m_Handle, s_NoHandle);
        }
        return *this;
    }

    File::~File()
    {
        if (m_Handle != s_NoHandle)
        {
            CloseHandle(handleOf(m_Handle));
        }
    }

    FileResult<std::size_t> File::read(std::uint64_t offset, std::span<std::byte> buffer) const
    {
        std::size_t done = 0;
        bool retried = false;
        while (done < buffer.size())
        {
            OVERLAPPED overlapped = at(offset + done);
            DWORD count = 0;
            const std::span<std::byte> rest = buffer.subspan(done, std::min(buffer.size() - done, s_MaxTransfer));
            if (!ReadFile(handleOf(m_Handle), rest.data(), static_cast<DWORD>(rest.size()), &count, &overlapped))
            {
                const DWORD error = GetLastError();
                if (error == ERROR_HANDLE_EOF)
                {
                    break;
                }
                // Title memory whose writes bJIT tracks is read-only until written once,
                // which the system's own writes do not do: written here, then read again.
                if (error != ERROR_NOACCESS || retried)
                {
                    return std::unexpected(errorOf(error));
                }
                touchPages(rest);
                retried = true;
                continue;
            }
            retried = false;
            if (count == 0)
            {
                break;
            }
            done += count;
        }
        return done;
    }

    FileResult<std::size_t> File::write(std::uint64_t offset, std::span<const std::byte> data) const
    {
        std::size_t done = 0;
        while (done < data.size())
        {
            OVERLAPPED overlapped = at(offset + done);
            DWORD count = 0;
            if (!WriteFile(handleOf(m_Handle), data.data() + done, static_cast<DWORD>(std::min(data.size() - done, s_MaxTransfer)), &count, &overlapped))
            {
                return lastError();
            }
            done += count;
        }
        return done;
    }

    FileResult<FileStatus> File::status() const
    {
        return statusOfHandle(handleOf(m_Handle));
    }

    FileResult<void> File::resize(std::uint64_t size) const
    {
        FILE_END_OF_FILE_INFO end{};
        end.EndOfFile.QuadPart = static_cast<LONGLONG>(size);
        if (!SetFileInformationByHandle(handleOf(m_Handle), FileEndOfFileInfo, &end, sizeof(end)))
        {
            return lastError();
        }
        return {};
    }

    FileResult<void> File::flush() const
    {
        if (!FlushFileBuffers(handleOf(m_Handle)))
        {
            return lastError();
        }
        return {};
    }

    FileResult<FileStatus> statusOf(const std::filesystem::path& path)
    {
        // Attributes only, for directories too, which backup semantics let it open.
        const HANDLE handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, s_Sharing, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
        {
            return lastError();
        }
        auto status = statusOfHandle(handle);
        CloseHandle(handle);
        return status;
    }

    FileResult<std::vector<DirectoryEntry>> listDirectory(const std::filesystem::path& path)
    {
        WIN32_FIND_DATAW found;
        const HANDLE search = FindFirstFileExW((path / L"*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (search == INVALID_HANDLE_VALUE)
        {
            return lastError();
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
                    .LastAccessTime = timeOf(found.ftLastAccessTime),
                    .LastWriteTime = timeOf(found.ftLastWriteTime),
                    // A search does not report the change time.
                    .ChangeTime = timeOf(found.ftLastWriteTime),
                },
            });
        }
        while (FindNextFileW(search, &found));
        const DWORD error = GetLastError();
        FindClose(search);
        if (error != ERROR_NO_MORE_FILES)
        {
            return std::unexpected(errorOf(error));
        }
        return entries;
    }

    FileResult<void> createDirectory(const std::filesystem::path& path)
    {
        if (!CreateDirectoryW(path.c_str(), nullptr))
        {
            return lastError();
        }
        return {};
    }

    FileResult<void> remove(const std::filesystem::path& path)
    {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES)
        {
            return lastError();
        }
        const BOOL removed = (attributes & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(path.c_str()) : DeleteFileW(path.c_str());
        if (!removed)
        {
            return lastError();
        }
        return {};
    }

    FileResult<void> rename(const std::filesystem::path& from, const std::filesystem::path& to, bool replace)
    {
        if (!MoveFileExW(from.c_str(), to.c_str(), replace ? MOVEFILE_REPLACE_EXISTING : 0))
        {
            return lastError();
        }
        return {};
    }

    FileResult<VolumeSpace> volumeSpace(const std::filesystem::path& path)
    {
        ULARGE_INTEGER available;
        ULARGE_INTEGER capacity;
        if (!GetDiskFreeSpaceExW(path.c_str(), &available, &capacity, nullptr))
        {
            return lastError();
        }
        return VolumeSpace{ capacity.QuadPart, available.QuadPart };
    }

    // Windows file systems match names without regard to case already.
    std::filesystem::path resolve(const std::filesystem::path& root, std::string_view relative)
    {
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
