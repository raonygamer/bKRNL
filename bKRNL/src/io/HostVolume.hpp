#pragma once

#include <bkrnl/io/Volume.hpp>

#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>

namespace bkrnl
{
    /// A volume that a host folder holds, or for a device opened for its sectors, a host file
    /// that holds them. Writable ones create their folder as they are first used.
    class HostVolume final : public Volume
    {
    public:
        /// What on the host holds the volume.
        enum class Layout : std::uint8_t
        {
            Folder,         ///< A host folder holds a hard disk partition's files.
            ReadOnlyFolder, ///< A host folder holds the disc's files, which the title may not change.
            /// A host file of the device's sectors, at the empty path; it starts empty, so
            /// unwritten sectors read as zeros.
            SectorFile,
        };

        /// Makes a volume over a host folder or file, which need not exist yet.
        ///
        /// @param hostRoot The folder, or for SectorFile, the file.
        /// @param volumeLayout What @p hostRoot is.
        HostVolume(std::filesystem::path hostRoot, Layout volumeLayout) noexcept :
            root(std::move(hostRoot)),
            layout(volumeLayout)
        {
        }

        /// @return Whether it is a ReadOnlyFolder.
        /// @note The volume reports it but does not enforce it; the IO manager refuses changes
        ///       to a read-only device.
        bool IsReadOnly() const noexcept override
        {
            return layout == Layout::ReadOnlyFolder;
        }

        host::FileResult<host::FileStatus> Status(std::string_view relative) const override;
        host::FileResult<std::unique_ptr<VolumeFile>> Open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const override;
        host::FileResult<void> MakeDirectory(std::string_view relative) const override;
        host::FileResult<std::vector<host::DirectoryEntry>> List(std::string_view relative) const override;
        host::FileResult<void> Remove(std::string_view relative) const override;
        host::FileResult<void> Rename(std::string_view from, std::string_view to, bool replace) const override;
        host::FileResult<host::VolumeSpace> GetSpace() const override;
        host::FileResult<void> Format() const override;
        std::string Describe(std::string_view relative) const override;

    private:
        /// Finds the host path of a volume path, matching existing names without regard to
        /// case; creates a writable volume's folder the first time.
        ///
        /// @param relative The volume path; ignored for a SectorFile, whose path is root.
        /// @return The host path, which need not exist.
        std::filesystem::path HostPath(std::string_view relative) const;
        /// Forgets host paths found, after names change.
        void Forget() const;

        std::filesystem::path root;         ///< The host folder, or for a SectorFile, the file.
        Layout layout;                      ///< What root is.
        mutable std::once_flag rootCreated; ///< Set once a writable volume's folder is created.
        mutable std::mutex mutex;           ///< Guards resolved.
        /// The host paths found for lower-cased volume paths that exist, so that each name is
        /// searched for once.
        mutable std::unordered_map<std::string, std::filesystem::path> resolved;
    };
}
