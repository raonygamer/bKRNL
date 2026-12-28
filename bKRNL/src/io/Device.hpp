#pragma once

#include <bkrnl/io/Volume.hpp>

#include <bjit/guest/Memory.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace bkrnl
{
    /// What a Device is.
    enum class DeviceKind : std::uint8_t
    {
        Disc,      ///< The game disc, \\Device\\CdRom0.
        Partition, ///< A hard disk partition, \\Device\\Harddisk0\\PartitionN.
        /// The whole hard disk, opened for its sectors. The Xbox keeps its own records, such
        /// as the table of cache partitions, in the sectors before the first partition.
        Disk
    };

    /// A storage device of the title's: the disc, a hard disk partition, or the whole disk,
    /// with the volume that holds its files, or for the disk its sectors.
    struct Device
    {
        std::string Name;              ///< Its object name, lower-cased, as the namespace matches it.
        DeviceKind Kind;               ///< What it is.
        std::uint32_t Partition;       ///< A partition's number; 0 for the disk and the disc.
        std::unique_ptr<Volume> Files; ///< The volume that holds its files, or the disk's sectors.
        /// The DEVICE_OBJECT in kernel data that the device's file objects point at.
        bjit::guest::Address Object;

        /// @return Whether it is opened for its sectors rather than its files: the whole disk.
        bool IsRaw() const noexcept
        {
            return Kind == DeviceKind::Disk;
        }

        /// @return Whether the title may not change it: the disc.
        bool IsReadOnly() const noexcept
        {
            return Kind == DeviceKind::Disc;
        }

        /// @return Its sector's bytes: 2048 on the disc, 512 on the hard disk.
        std::uint32_t GetSectorSize() const noexcept
        {
            return Kind == DeviceKind::Disc ? 2048 : 512;
        }
    };
}
