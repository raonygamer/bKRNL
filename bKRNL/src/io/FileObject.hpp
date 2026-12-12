#pragma once

#include "host/HostFile.hpp"
#include "io/Device.hpp"
#include "memory/Pool.hpp"
#include "objects/KernelObject.hpp"

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace bkrnl
{
    // An open file or directory on a device. Its body is a FILE_OBJECT from pool, whose
    // event a wait on the file waits for.
    class FileObject final : public KernelObject
    {
    public:
        FileObject(Pool& pool, bjit::guest::Address body, const Device& device, std::string relativePath, std::unique_ptr<VolumeFile> file, bool volume, bool write, bool synchronous) noexcept;
        ~FileObject() override;

        bjit::guest::Address waitObject() const noexcept override;

        const Device& device() const noexcept
        {
            return m_Device;
        }

        // The path below the device's root, '\'-separated, without a leading separator.
        const std::string& relativePath() const noexcept
        {
            return m_RelativePath;
        }

        // The open file, for regular files and the disk's sectors.
        const VolumeFile* file() const noexcept
        {
            return m_File.get();
        }

        bool isDirectory() const noexcept
        {
            return !m_File && !m_Volume;
        }

        // Whether it is a partition's volume, opened for its sectors.
        bool isVolume() const noexcept
        {
            return m_Volume;
        }

        bool canWrite() const noexcept
        {
            return m_Write;
        }

        // Whether requests complete before they return and use the file position.
        bool isSynchronous() const noexcept
        {
            return m_Synchronous;
        }

        std::int64_t position() const noexcept;
        void setPosition(std::int64_t position) noexcept;

        // Records its path after a rename.
        void moved(std::string relativePath);

        // Guards the position and the directory listing.
        std::mutex Mutex;
        // A directory's listing, taken by its first query.
        std::optional<std::vector<host::DirectoryEntry>> Listing;
        std::size_t NextEntry = 0;
        std::string Mask;
        // Set by FileDispositionInformation or FILE_DELETE_ON_CLOSE: removed as it closes.
        bool DeletePending = false;

    private:
        Pool& m_Pool;
        const Device& m_Device;
        std::string m_RelativePath;
        std::unique_ptr<VolumeFile> m_File;
        bool m_Volume;
        bool m_Write;
        bool m_Synchronous;
    };
}
