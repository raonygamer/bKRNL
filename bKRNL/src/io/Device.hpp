#pragma once

#include "io/Volume.hpp"

#include <bjit/guest/Memory.hpp>

#include <cstdint>
#include <memory>
#include <string>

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

    // A storage device of the title's: the disc, a hard disk partition, or the whole disk,
    // with the volume that holds its files, or for the disk its sectors.
    struct Device
    {
        // Lower-cased, as the namespace matches it.
        std::string Name;
        DeviceKind Kind;
        std::uint32_t Partition;
        std::unique_ptr<Volume> Files;
        // The DEVICE_OBJECT in kernel data that the device's file objects point at.
        bjit::guest::Address Object;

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
    };
}
