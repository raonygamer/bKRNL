#pragma once

#include <bjit/Memory.hpp>

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>

namespace bkrnl
{
    enum class DeviceKind : std::uint8_t
    {
        Disc,
        Partition,
        // The whole hard disk, opened for its sectors. The Xbox keeps its own records, such
        // as the table of cache partitions, in the sectors before the first partition.
        Disk
    };

    // A storage device of the title's, backed by a host folder: the disc, or a hard disk
    // partition; or, for the whole disk, a host file that holds its sectors.
    struct Device
    {
        // Lower-cased, as the namespace matches it.
        std::string Name;
        DeviceKind Kind;
        std::uint32_t Partition;
        std::filesystem::path Root;
        // The DEVICE_OBJECT in kernel data that the device's file objects point at.
        bjit::Address Object;

        bool isRaw() const noexcept
        {
            return Kind == DeviceKind::Disk;
        }

        bool readOnly() const noexcept
        {
            return Kind == DeviceKind::Disc;
        }

        std::uint32_t sectorSize() const noexcept
        {
            return Kind == DeviceKind::Disc ? 2048 : 512;
        }

        // Partition folders are created when first used.
        mutable std::once_flag RootCreated;

        // Host paths found for lower-cased relative paths, so that each name is searched
        // for once. Writable devices drop entries as names change.
        mutable std::mutex ResolvedMutex;
        mutable std::unordered_map<std::string, std::filesystem::path> Resolved;
    };
}
