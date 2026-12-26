#pragma once

#include <bkrnl/Export.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// The host backend's files: the file system primitives the IO manager builds the title's
/// files on, implemented natively on Linux and on Windows.
namespace bkrnl::host
{
    /// Why a host file operation failed, mapped from the host's own error codes.
    enum class FileError : std::uint8_t
    {
        NotFound,       ///< The file does not exist.
        PathNotFound,   ///< A directory on the way to the file does not exist, or the name is invalid.
        Exists,         ///< The file exists where a new one was asked for.
        AccessDenied,   ///< The host refuses the access, or the file is in use or write-protected.
        IsDirectory,    ///< A directory where a regular file was asked for.
        NotDirectory,   ///< A regular file where a directory was asked for.
        NotEmpty,       ///< The directory to remove still holds entries.
        DiskFull,       ///< The host volume, or the user's quota, has no room left.
        NotImplemented, ///< The operation is not implemented on this host.
        Other           ///< Any other host error.
    };

    /// The result of a host file operation: its value, or why it failed.
    ///
    /// @tparam T The value on success.
    template <typename T>
    using FileResult = std::expected<T, FileError>;

    /// What the host reports about a file or directory.
    ///
    /// Times are in 100 ns units since 1601, as the kernel reports them.
    struct FileStatus
    {
        bool Directory;               ///< Whether it is a directory.
        bool ReadOnly;                ///< Whether the host forbids writing it.
        std::uint64_t Size;           ///< Its size in bytes; zero for a directory.
        std::uint64_t AllocationSize; ///< The bytes the host allocated for it.
        std::int64_t LastAccessTime;  ///< When it was last read.
        std::int64_t LastWriteTime;   ///< When it was last written.
        std::int64_t ChangeTime;      ///< When its data or attributes last changed.
    };

    /// One entry of a host directory.
    struct DirectoryEntry
    {
        std::string Name;  ///< Its name, as the host spells it.
        FileStatus Status; ///< What the host reports about it.
    };

    /// The size of a host volume and its free space, in bytes.
    struct VolumeSpace
    {
        std::uint64_t Capacity;  ///< The volume's size.
        std::uint64_t Available; ///< The bytes the caller may still use.
    };

    /// How File::Open treats a file that does or does not exist.
    enum class OpenMode : std::uint8_t
    {
        Existing, ///< Fails when the file does not exist.
        New,      ///< Fails when the file exists.
        Always    ///< Opens the file, or creates it.
    };

    /// An open regular file. Reads and writes take explicit offsets, so one file serves
    /// concurrent requests.
    class BKRNL_API File
    {
    public:
        /// Opens a regular file, creating it where @p mode lets it.
        ///
        /// @param path The file's host path.
        /// @param mode Whether the file must exist, must not, or may either way.
        /// @param write Whether to open it for writing as well as reading.
        /// @param truncate Whether to empty it once open.
        /// @return The file, IsDirectory where @p path names a directory, or the host's error
        ///         where it cannot be opened (NotFound, Exists, AccessDenied, ...).
        static FileResult<File> Open(const std::filesystem::path& path, OpenMode mode, bool write, bool truncate);

        /// Takes over another file's handle, leaving it with none.
        ///
        /// @param other The file to take the handle from.
        File(File&& other) noexcept;
        /// Closes this file and takes over another's handle, leaving it with none.
        ///
        /// @param other The file to take the handle from.
        /// @return This file.
        File& operator=(File&& other) noexcept;
        File(const File&) = delete;
        File& operator=(const File&) = delete;
        /// Closes the file, unless it was moved from.
        ~File();

        /// Reads from the file at an offset, leaving no position behind.
        ///
        /// @param offset Where in the file to start.
        /// @param buffer Where to put the bytes; reading stops when it is full.
        /// @return The bytes transferred, fewer than asked at the end of the file, or the host's
        ///         error.
        FileResult<std::size_t> Read(std::uint64_t offset, std::span<std::byte> buffer) const;
        /// Writes to the file at an offset, extending it where the data runs past its end.
        ///
        /// @param offset Where in the file to start.
        /// @param data The bytes to write, all of them.
        /// @return The bytes transferred, or the host's error, such as DiskFull.
        FileResult<std::size_t> Write(std::uint64_t offset, std::span<const std::byte> data) const;
        /// @return What the host reports about the open file, or the host's error.
        FileResult<FileStatus> GetStatus() const;
        /// Sets the file's size, cutting it or extending it with zeros.
        ///
        /// @param size The new size in bytes.
        /// @return Nothing, or the host's error.
        FileResult<void> Resize(std::uint64_t size) const;
        /// Writes the file's data through to the host's storage.
        ///
        /// @return Nothing, or the host's error.
        FileResult<void> Flush() const;

    private:
        /// Wraps an open native handle.
        ///
        /// @param nativeHandle A file descriptor on Linux, a HANDLE on Windows.
        explicit File(std::intptr_t nativeHandle) noexcept :
            handle(nativeHandle)
        {
        }

        /// The native handle: a file descriptor on Linux, a HANDLE on Windows; -1 or
        /// INVALID_HANDLE_VALUE once moved from.
        std::intptr_t handle;
    };

    /// Reads what the host reports about a file or directory, without opening it for access.
    ///
    /// @param path The host path.
    /// @return Its status, or the host's error, such as NotFound.
    BKRNL_API FileResult<FileStatus> StatusOf(const std::filesystem::path& path);
    /// Lists a host directory, without its "." and ".." entries.
    ///
    /// @param path The directory's host path.
    /// @return Its entries in the host's order, or the host's error where it cannot be opened.
    ///         Entries whose status cannot be read are left out.
    BKRNL_API FileResult<std::vector<DirectoryEntry>> ListDirectory(const std::filesystem::path& path);
    /// Makes a host directory.
    ///
    /// @param path The new directory's host path; its parent must exist.
    /// @return Nothing, or the host's error, such as Exists or NotFound.
    BKRNL_API FileResult<void> MakeDirectory(const std::filesystem::path& path);
    /// Removes a file or an empty directory.
    ///
    /// @param path The host path.
    /// @return Nothing, or the host's error, such as NotEmpty.
    BKRNL_API FileResult<void> Remove(const std::filesystem::path& path);
    /// Renames or moves a file or directory.
    ///
    /// @param from Its host path.
    /// @param to Its new host path.
    /// @param replace Whether to replace what is at @p to; Exists where it may not.
    /// @return Nothing, or the host's error.
    BKRNL_API FileResult<void> Rename(const std::filesystem::path& from, const std::filesystem::path& to, bool replace);
    /// Reads the size and free space of the host volume a path is on.
    ///
    /// @param path A host path on the volume.
    /// @return Its space, or the host's error.
    BKRNL_API FileResult<VolumeSpace> GetVolumeSpace(const std::filesystem::path& path);

    /// Finds the host path of @p relative under @p root, whose components match host names
    /// without regard to case, as Xbox file systems do. Components past the last existing one
    /// are kept as given, for files about to be created.
    ///
    /// @param root The host directory the path is relative to.
    /// @param relative '\'-separated components; empty ones are skipped.
    /// @return The host path, which need not exist.
    BKRNL_API std::filesystem::path Resolve(const std::filesystem::path& root, std::string_view relative);
}
