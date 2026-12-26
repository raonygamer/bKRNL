#pragma once

#include "io/Device.hpp"
#include "memory/Pool.hpp"
#include "objects/KernelObject.hpp"
#include <bkrnl/host/HostFile.hpp>

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace bkrnl
{
    /// An open file or directory on a device. Its body is a FILE_OBJECT from pool, whose
    /// event a wait on the file waits for.
    class FileObject final : public KernelObject
    {
    public:
        /// Makes the object and writes its FILE_OBJECT, its event signaled.
        ///
        /// @param kernelPool The pool the body came from, which the object frees it to.
        /// @param bodyAddress The body's guest address, a FILE_OBJECT.
        /// @param owningDevice The device it is open on, which must outlive it.
        /// @param devicePath Its path below the device's root.
        /// @param volumeFile The open file, for regular files and the disk's sectors; null for
        ///        a directory or a partition's volume.
        /// @param wholeVolume Whether it is a partition's volume, opened for its sectors.
        /// @param writable Whether the title may write it.
        /// @param synchronousIO Whether it was opened for synchronous IO.
        FileObject(Pool& kernelPool, bjit::guest::Address bodyAddress, const Device& owningDevice, std::string devicePath, std::unique_ptr<VolumeFile> volumeFile, bool wholeVolume, bool writable, bool synchronousIO) noexcept;
        /// Closes the file, removes it where DeletePending is set, and frees the body to pool.
        ~FileObject() override;

        /// @return The FILE_OBJECT's Event, signaled while no request is in flight.
        bjit::guest::Address GetWaitObject() const noexcept override;

        /// @return The device the file is open on.
        const Device& GetDevice() const noexcept
        {
            return device;
        }

        /// @return The path below the device's root, '\'-separated, without a leading
        ///         separator.
        const std::string& GetRelativePath() const noexcept
        {
            return relativePath;
        }

        /// @return The open file, for regular files and the disk's sectors; null otherwise.
        const VolumeFile* GetFile() const noexcept
        {
            return file.get();
        }

        /// @return Whether it is a directory: neither a file nor a volume.
        bool IsDirectory() const noexcept
        {
            return !file && !volume;
        }

        /// @return Whether it is a partition's volume, opened for its sectors.
        bool IsVolume() const noexcept
        {
            return volume;
        }

        /// @return Whether the title may write it.
        bool CanWrite() const noexcept
        {
            return write;
        }

        /// @return Whether requests complete before they return and use the file position.
        bool IsSynchronous() const noexcept
        {
            return synchronous;
        }

        /// @return The file position, the FILE_OBJECT's CurrentByteOffset.
        /// @note Hold Mutex.
        std::int64_t GetPosition() const noexcept;
        /// Sets the file position, the FILE_OBJECT's CurrentByteOffset.
        ///
        /// @param position The new position.
        /// @note Hold Mutex.
        void SetPosition(std::int64_t position) noexcept;

        /// Records its path after a rename.
        ///
        /// @param renamedPath Its new path below the device's root.
        void Moved(std::string renamedPath);

        std::mutex Mutex; ///< Guards the position and the directory listing.
        /// A directory's listing, taken by its first query or one that restarts the scan.
        std::optional<std::vector<host::DirectoryEntry>> Listing;
        std::size_t NextEntry = 0; ///< The index in Listing that the next query starts at.
        /// The mask names are matched to: the first query's, or a restarting one's; "*" where
        /// none was given.
        std::string Mask;
        /// Set by FileDispositionInformation or FILE_DELETE_ON_CLOSE: removed as it closes.
        bool DeletePending = false;

    private:
        Pool& pool;                       ///< The pool the body came from.
        const Device& device;             ///< The device it is open on.
        std::string relativePath;         ///< Its path below the device's root.
        std::unique_ptr<VolumeFile> file; ///< The open file, or null for a directory or volume.
        bool volume;                      ///< Whether it is a partition's volume.
        bool write;                       ///< Whether the title may write it.
        bool synchronous;                 ///< Whether it was opened for synchronous IO.
    };
}
