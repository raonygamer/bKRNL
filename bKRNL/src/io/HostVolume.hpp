#pragma once

#include "io/Volume.hpp"

#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>

namespace bkrnl
{
    // A volume that a host folder holds, or for a device opened for its sectors, a host file
    // that holds them. Writable ones create their folder as they are first used.
    class HostVolume final : public Volume
    {
    public:
        enum class Layout : std::uint8_t
        {
            Folder,
            ReadOnlyFolder,
            // A host file of the device's sectors, at the empty path; it starts empty, so
            // unwritten sectors read as zeros.
            SectorFile,
        };

        HostVolume(std::filesystem::path root, Layout layout) noexcept :
            m_Root(std::move(root)),
            m_Layout(layout)
        {
        }

        bool readOnly() const noexcept override
        {
            return m_Layout == Layout::ReadOnlyFolder;
        }

        host::FileResult<host::FileStatus> status(std::string_view relative) const override;
        host::FileResult<std::unique_ptr<VolumeFile>> open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const override;
        host::FileResult<void> createDirectory(std::string_view relative) const override;
        host::FileResult<std::vector<host::DirectoryEntry>> list(std::string_view relative) const override;
        host::FileResult<void> remove(std::string_view relative) const override;
        host::FileResult<void> rename(std::string_view from, std::string_view to, bool replace) const override;
        host::FileResult<host::VolumeSpace> space() const override;
        host::FileResult<void> format() const override;
        std::string describe(std::string_view relative) const override;

    private:
        // The host path of relative, matching existing names without regard to case.
        std::filesystem::path hostPath(std::string_view relative) const;
        // Forgets host paths found, after names change.
        void forget() const;

        std::filesystem::path m_Root;
        Layout m_Layout;
        mutable std::once_flag m_RootCreated;
        // Host paths found for lower-cased relative paths, so that each name is searched for
        // once.
        mutable std::mutex m_Mutex;
        mutable std::unordered_map<std::string, std::filesystem::path> m_Resolved;
    };
}
