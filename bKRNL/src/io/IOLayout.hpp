#pragma once

#include "dispatch/DispatcherLayout.hpp"

#include <cstddef>
#include <cstdint>

/// @file
/// The IO manager's structures as titles see them, from the public xboxkrnl headers.

namespace bkrnl::layout
{
    /// IO_STATUS_BLOCK: how an IO request ended, which the kernel stores where the title asks.
    struct IO_STATUS_BLOCK
    {
        std::uint32_t Status;      ///< The request's NTSTATUS.
        std::uint32_t Information; ///< What the request reports besides, such as the bytes transferred.
    };

    /// DEVICE_OBJECT::Type, IO_TYPE_DEVICE.
    constexpr std::int16_t DeviceObjectType = 3;
    /// FILE_OBJECT::Type, IO_TYPE_FILE.
    constexpr std::int16_t FileObjectType = 5;

    /// DEVICE_OBJECT: a device, as the file objects open on it point at it.
    ///
    /// @note SectorSize is at 0x20, which the static_assert below it checks.
    struct DEVICE_OBJECT
    {
        std::int16_t Type;                  ///< DeviceObjectType.
        std::uint16_t Size;                 ///< The structure's size in bytes.
        std::int32_t ReferenceCount;        ///< The references to it.
        Address DriverObject;               ///< Its driver's DRIVER_OBJECT; zero here.
        Address MountedOrSelfDevice;        ///< The device mounted on it, or itself.
        Address CurrentIrp;                 ///< The IRP it is carrying out; zero here.
        std::uint32_t Flags;                ///< DO_ flags.
        Address DeviceExtension;            ///< Its driver's data; zero here.
        std::uint8_t DeviceType;            ///< FILE_DEVICE_ type: CD-ROM or disk.
        std::uint8_t StartIoFlags;          ///< Its driver's StartIo state.
        std::int8_t StackSize;              ///< The IRP stack locations a request needs.
        std::uint8_t DeletePending;         ///< Whether it is being deleted.
        std::uint32_t SectorSize;           ///< The bytes of its sectors.
        std::uint32_t AlignmentRequirement; ///< The alignment its buffers need, less one.
        std::uint8_t Reserved[0x20];        ///< The rest, which the kernel leaves zero.
    };

    static_assert(offsetof(DEVICE_OBJECT, SectorSize) == 0x20);

    /// FILE_OBJECT: an open file, the body of a FileObject.
    ///
    /// @note CurrentByteOffset is at 0x18, as LARGE_INTEGER is 8-byte aligned on the Xbox's
    ///       compiler too; Event is at 0x3C, and the whole is 0x50 bytes. The static_asserts
    ///       below it check them.
    struct FILE_OBJECT
    {
        std::int16_t Type;              ///< FileObjectType.
        std::uint8_t AccessFlags;       ///< The access it was opened for.
        std::uint8_t Flags;             ///< FO_ flags.
        Address DeviceObject;           ///< The DEVICE_OBJECT it is open on.
        Address FsContext;              ///< The file system's data; zero here.
        Address FsContext2;             ///< The file system's data; zero here.
        std::uint32_t FinalStatus;      ///< The NTSTATUS of its last request.
        std::int64_t CurrentByteOffset; ///< The file position, for synchronous IO.
        Address RelatedFileObject;      ///< The directory it was opened relative to.
        Address CompletionContext;      ///< Its IO completion port's context.
        std::int32_t LockCount;         ///< The byte-range locks on it.
        KEVENT Lock;                    ///< Signaled while no thread holds the file.
        KEVENT Event;                   ///< Signaled while no request on it is in flight.
    };

    static_assert(offsetof(FILE_OBJECT, CurrentByteOffset) == 0x18);
    static_assert(offsetof(FILE_OBJECT, Event) == 0x3C);
    static_assert(sizeof(FILE_OBJECT) == 0x50);

    /// FILE_NETWORK_OPEN_INFORMATION, which NtQueryFullAttributesFile returns.
    ///
    /// Times are in 100 ns units since 1601.
    struct FileNetworkOpenInformation
    {
        std::int64_t CreationTime;    ///< When it was created.
        std::int64_t LastAccessTime;  ///< When it was last read.
        std::int64_t LastWriteTime;   ///< When it was last written.
        std::int64_t ChangeTime;      ///< When its data or attributes last changed.
        std::int64_t AllocationSize;  ///< The bytes allocated for it.
        std::int64_t EndOfFile;       ///< Its size in bytes.
        std::uint32_t FileAttributes; ///< FILE_ATTRIBUTE_ flags.
        std::uint32_t Reserved;       ///< Padding.
    };

    static_assert(sizeof(FileNetworkOpenInformation) == 0x38);

    /// FILE_BASIC_INFORMATION, which FileBasicInformation queries and sets.
    ///
    /// Times are in 100 ns units since 1601.
    struct FileBasicInformation
    {
        std::int64_t CreationTime;    ///< When it was created.
        std::int64_t LastAccessTime;  ///< When it was last read.
        std::int64_t LastWriteTime;   ///< When it was last written.
        std::int64_t ChangeTime;      ///< When its data or attributes last changed.
        std::uint32_t FileAttributes; ///< FILE_ATTRIBUTE_ flags.
        std::uint32_t Reserved;       ///< Padding.
    };

    static_assert(sizeof(FileBasicInformation) == 0x28);

    /// FILE_STANDARD_INFORMATION, which FileStandardInformation queries.
    struct FileStandardInformation
    {
        std::int64_t AllocationSize; ///< The bytes allocated for it.
        std::int64_t EndOfFile;      ///< Its size in bytes.
        std::uint32_t NumberOfLinks; ///< The names it has.
        std::uint8_t DeletePending;  ///< Whether it is removed as it closes.
        std::uint8_t Directory;      ///< Whether it is a directory.
        std::uint8_t Reserved[2];    ///< Padding.
    };

    static_assert(sizeof(FileStandardInformation) == 0x18);

    /// FILE_DIRECTORY_INFORMATION, with the Xbox's 8-bit names: one entry of a directory
    /// listing, its name following it.
    ///
    /// Times are in 100 ns units since 1601.
    struct FileDirectoryInformation
    {
        std::uint32_t NextEntryOffset; ///< The bytes to the next entry, 0 for the last.
        std::uint32_t FileIndex;       ///< Its index in the directory.
        std::int64_t CreationTime;     ///< When it was created.
        std::int64_t LastAccessTime;   ///< When it was last read.
        std::int64_t LastWriteTime;    ///< When it was last written.
        std::int64_t ChangeTime;       ///< When its data or attributes last changed.
        std::int64_t EndOfFile;        ///< Its size in bytes.
        std::int64_t AllocationSize;   ///< The bytes allocated for it.
        std::uint32_t FileAttributes;  ///< FILE_ATTRIBUTE_ flags.
        std::uint32_t FileNameLength;  ///< The bytes of its name.
    };

    static_assert(sizeof(FileDirectoryInformation) == 0x40);

    /// FILE_FS_SIZE_INFORMATION, which FileFsSizeInformation queries.
    struct FileFsSizeInformation
    {
        std::int64_t TotalAllocationUnits;      ///< The volume's clusters.
        std::int64_t AvailableAllocationUnits;  ///< Its free clusters.
        std::uint32_t SectorsPerAllocationUnit; ///< The sectors of a cluster.
        std::uint32_t BytesPerSector;           ///< The bytes of a sector.
    };

    static_assert(sizeof(FileFsSizeInformation) == 0x18);

    /// FILE_FS_FULL_SIZE_INFORMATION, which FileFsFullSizeInformation queries.
    struct FileFsFullSizeInformation
    {
        std::int64_t TotalAllocationUnits;           ///< The volume's clusters.
        std::int64_t CallerAvailableAllocationUnits; ///< The free clusters the caller may use.
        std::int64_t ActualAvailableAllocationUnits; ///< Its free clusters.
        std::uint32_t SectorsPerAllocationUnit;      ///< The sectors of a cluster.
        std::uint32_t BytesPerSector;                ///< The bytes of a sector.
    };

    static_assert(sizeof(FileFsFullSizeInformation) == 0x20);

    /// PARTITION_INFORMATION, which IOCTL_DISK_GET_PARTITION_INFO returns.
    struct PartitionInformation
    {
        std::int64_t StartingOffset;      ///< Where the partition starts on the disk, in bytes.
        std::int64_t PartitionLength;     ///< Its size in bytes.
        std::uint32_t HiddenSectors;      ///< The sectors before it that it hides.
        std::uint32_t PartitionNumber;    ///< Its number.
        std::uint8_t PartitionType;       ///< Its type, as a partition table gives it.
        std::uint8_t BootIndicator;       ///< Whether it is bootable.
        std::uint8_t RecognizedPartition; ///< Whether the system recognizes its type.
        std::uint8_t RewritePartition;    ///< Whether its entry is to be rewritten.
    };

    static_assert(sizeof(PartitionInformation) == 0x20);

    /// DISK_GEOMETRY, which IOCTL_DISK_GET_DRIVE_GEOMETRY and IOCTL_CDROM_GET_DRIVE_GEOMETRY
    /// return.
    struct DiskGeometry
    {
        std::int64_t Cylinders;          ///< The disk's cylinders.
        std::uint32_t MediaType;         ///< MEDIA_TYPE: RemovableMedia or FixedMedia.
        std::uint32_t TracksPerCylinder; ///< The tracks of a cylinder.
        std::uint32_t SectorsPerTrack;   ///< The sectors of a track.
        std::uint32_t BytesPerSector;    ///< The bytes of a sector.
    };

    static_assert(sizeof(DiskGeometry) == 0x18);
}
