#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The host backend's files: the file system primitives the IO manager builds the title's
// files on. Linux implements them natively; Windows does not implement them yet and fails
// every call with NotImplemented.
namespace bkrnl::host
{
    enum class FileError : std::uint8_t
    {
        NotFound,
        PathNotFound,
        Exists,
        AccessDenied,
        IsDirectory,
        NotDirectory,
        NotEmpty,
        DiskFull,
        NotImplemented,
        Other
    };

    template <typename T>
    using FileResult = std::expected<T, FileError>;

    // Times in 100 ns units since 1601, as the kernel reports them.
    struct FileStatus
    {
        bool Directory;
        bool ReadOnly;
        std::uint64_t Size;
        std::uint64_t AllocationSize;
        std::int64_t LastAccessTime;
        std::int64_t LastWriteTime;
        std::int64_t ChangeTime;
    };

    struct DirectoryEntry
    {
        std::string Name;
        FileStatus Status;
    };

    struct VolumeSpace
    {
        std::uint64_t Capacity;
        std::uint64_t Available;
    };

    enum class OpenMode : std::uint8_t
    {
        // Fails when the file does not exist.
        Existing,
        // Fails when the file exists.
        New,
        // Opens the file, or creates it.
        Always
    };

    // An open regular file. Reads and writes take explicit offsets, so one file serves
    // concurrent requests.
    class File
    {
    public:
        static FileResult<File> open(const std::filesystem::path& path, OpenMode mode, bool write, bool truncate);

        File(File&& other) noexcept;
        File& operator=(File&& other) noexcept;
        File(const File&) = delete;
        File& operator=(const File&) = delete;
        ~File();

        // Returns the bytes transferred, fewer than asked at the end of the file.
        FileResult<std::size_t> read(std::uint64_t offset, std::span<std::byte> buffer) const;
        FileResult<std::size_t> write(std::uint64_t offset, std::span<const std::byte> data) const;
        FileResult<FileStatus> status() const;
        FileResult<void> resize(std::uint64_t size) const;
        FileResult<void> flush() const;

    private:
        explicit File(std::intptr_t handle) noexcept :
            m_Handle(handle)
        {
        }

        std::intptr_t m_Handle;
    };

    FileResult<FileStatus> statusOf(const std::filesystem::path& path);
    FileResult<std::vector<DirectoryEntry>> listDirectory(const std::filesystem::path& path);
    FileResult<void> createDirectory(const std::filesystem::path& path);
    // Removes a file or an empty directory.
    FileResult<void> remove(const std::filesystem::path& path);
    FileResult<void> rename(const std::filesystem::path& from, const std::filesystem::path& to, bool replace);
    FileResult<VolumeSpace> volumeSpace(const std::filesystem::path& path);

    // Finds the host path of relative, a path of '\'-separated components under root, whose
    // components match host names without regard to case, as Xbox file systems do. Components
    // past the last existing one are kept as given, for files about to be created.
    std::filesystem::path resolve(const std::filesystem::path& root, std::string_view relative);
}
