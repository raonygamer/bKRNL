#pragma once

#include "host/HostFile.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bkrnl
{
    // A file open on a Volume. Reads and writes take explicit offsets, so one file serves
    // concurrent requests.
    class VolumeFile
    {
    public:
        virtual ~VolumeFile() = default;

        // Returns the bytes transferred, fewer than asked at the end of the file.
        virtual host::FileResult<std::size_t> read(std::uint64_t offset, std::span<std::byte> buffer) const = 0;
        virtual host::FileResult<std::size_t> write(std::uint64_t offset, std::span<const std::byte> data) const = 0;
        virtual host::FileResult<host::FileStatus> status() const = 0;
        virtual host::FileResult<void> resize(std::uint64_t size) const = 0;
        virtual host::FileResult<void> flush() const = 0;
    };

    // The file system of a device: what its paths name and hold. Paths are relative to its
    // root, '\'-separated, and match names without regard to case, as Xbox file systems do;
    // an empty one is the root. Thread-safe.
    class Volume
    {
    public:
        virtual ~Volume() = default;

        virtual bool readOnly() const noexcept = 0;
        virtual host::FileResult<host::FileStatus> status(std::string_view relative) const = 0;
        // A regular file; on a device opened for its sectors, those, at the empty path.
        virtual host::FileResult<std::unique_ptr<VolumeFile>> open(std::string_view relative, host::OpenMode mode, bool write, bool truncate) const = 0;
        virtual host::FileResult<void> createDirectory(std::string_view relative) const = 0;
        virtual host::FileResult<std::vector<host::DirectoryEntry>> list(std::string_view relative) const = 0;
        // Removes a file or an empty directory.
        virtual host::FileResult<void> remove(std::string_view relative) const = 0;
        virtual host::FileResult<void> rename(std::string_view from, std::string_view to, bool replace) const = 0;
        virtual host::FileResult<host::VolumeSpace> space() const = 0;
        // Empties the volume, as a title formatting it does.
        virtual host::FileResult<void> format() const = 0;
        // Where relative is, for the log.
        virtual std::string describe(std::string_view relative) const = 0;
    };

    // The path of relative's parent directory, the root's being itself.
    inline std::string_view parentOf(std::string_view relative) noexcept
    {
        const std::size_t separator = relative.rfind('\\');
        return separator == std::string_view::npos ? std::string_view() : relative.substr(0, separator);
    }
}
