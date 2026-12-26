#pragma once

#include <bkrnl/host/HostFile.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bkrnl
{
    /// A file open on a Volume. Reads and writes take explicit offsets, so one file serves
    /// concurrent requests.
    class VolumeFile
    {
    public:
        virtual ~VolumeFile() = default;

        /// Reads from the file at an offset.
        ///
        /// @param offset Where in the file to start.
        /// @param buffer Where to put the bytes.
        /// @return The bytes transferred, fewer than asked at the end of the file, or why it
        ///         failed.
        virtual host::FileResult<std::size_t> Read(std::uint64_t offset, std::span<std::byte> buffer) const = 0;
        /// Writes to the file at an offset.
        ///
        /// @param offset Where in the file to start.
        /// @param data The bytes to write.
        /// @return The bytes transferred, or why it failed: AccessDenied on a read-only volume.
        virtual host::FileResult<std::size_t> Write(std::uint64_t offset, std::span<const std::byte> data) const = 0;
        /// @return What the volume reports about the open file, or why it failed.
        virtual host::FileResult<host::FileStatus> GetStatus() const = 0;
        /// Sets the file's size.
        ///
        /// @param size The new size in bytes.
        /// @return Nothing, or why it failed: AccessDenied on a read-only volume.
        virtual host::FileResult<void> Resize(std::uint64_t size) const = 0;
        /// Writes the file's data through to storage.
        ///
        /// @return Nothing, or why it failed.
        virtual host::FileResult<void> Flush() const = 0;
    };

    /// The file system of a device: what its paths name and hold.
    ///
    /// Paths are relative to its root, '\'-separated, and match names without regard to
    /// case, as Xbox file systems do; an empty one is the root.
    ///
    /// @note Thread-safe.
    class Volume
    {
    public:
        virtual ~Volume() = default;

        /// @return Whether the volume refuses every change to it.
        virtual bool IsReadOnly() const noexcept = 0;
        /// Reads what the volume holds about a file or directory.
        ///
        /// @param relative Its path.
        /// @return Its status, or why it failed, such as NotFound.
        virtual host::FileResult<host::FileStatus> Status(std::string_view relative) const = 0;
        /// Opens a regular file; on a device opened for its sectors, those, at the empty path.
        ///
        /// @param relative The file's path.
        /// @param mode Whether the file must exist, must not, or may either way.
        /// @param write Whether to open it for writing as well as reading.
        /// @param truncate Whether to empty it once open.
        /// @return The open file, or why it failed: IsDirectory for a directory, AccessDenied
        ///         for a change to a read-only volume, or the backend's error.
        virtual host::FileResult<std::unique_ptr<VolumeFile>> Open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const = 0;
        /// Makes a directory.
        ///
        /// @param relative The new directory's path; its parent must exist.
        /// @return Nothing, or why it failed, such as Exists or AccessDenied.
        virtual host::FileResult<void> MakeDirectory(std::string_view relative) const = 0;
        /// Lists a directory.
        ///
        /// @param relative The directory's path.
        /// @return Its entries, or why it failed, such as NotFound or NotDirectory.
        virtual host::FileResult<std::vector<host::DirectoryEntry>> List(std::string_view relative) const = 0;
        /// Removes a file or an empty directory.
        ///
        /// @param relative Its path.
        /// @return Nothing, or why it failed, such as NotEmpty or AccessDenied.
        virtual host::FileResult<void> Remove(std::string_view relative) const = 0;
        /// Renames or moves a file or directory within the volume.
        ///
        /// @param from Its path.
        /// @param to Its new path.
        /// @param replace Whether to replace what is at @p to.
        /// @return Nothing, or why it failed, such as Exists where it may not replace.
        virtual host::FileResult<void> Rename(std::string_view from, std::string_view to, bool replace) const = 0;
        /// @return The volume's size and free space, or why it failed.
        virtual host::FileResult<host::VolumeSpace> GetSpace() const = 0;
        /// Empties the volume, as a title formatting it does.
        ///
        /// @return Nothing, or why it failed: AccessDenied on a read-only volume.
        virtual host::FileResult<void> Format() const = 0;
        /// Tells where a path is, for the log.
        ///
        /// @param relative The path.
        /// @return A description of where it is, such as its host path.
        virtual std::string Describe(std::string_view relative) const = 0;
    };

    /// Gives the path of a parent directory.
    ///
    /// @param relative A volume path.
    /// @return The path of its parent directory; the root's is the root, the empty path.
    inline std::string_view ParentOf(std::string_view relative) noexcept
    {
        const std::size_t separator = relative.rfind('\\');
        return separator == std::string_view::npos ? std::string_view() : relative.substr(0, separator);
    }
}
