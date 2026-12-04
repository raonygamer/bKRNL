#pragma once

#include "dispatch/DispatcherLayout.hpp"

#include <cstddef>
#include <cstdint>

// The IO manager's structures as titles see them, from the public xboxkrnl headers.
namespace bkrnl::layout
{
    struct IO_STATUS_BLOCK
    {
        std::uint32_t Status;
        std::uint32_t Information;
    };

    constexpr std::int16_t DeviceObjectType = 3;
    constexpr std::int16_t FileObjectType = 5;

    struct DEVICE_OBJECT
    {
        std::int16_t Type;
        std::uint16_t Size;
        std::int32_t ReferenceCount;
        Address DriverObject;
        Address MountedOrSelfDevice;
        Address CurrentIrp;
        std::uint32_t Flags;
        Address DeviceExtension;
        std::uint8_t DeviceType;
        std::uint8_t StartIoFlags;
        std::int8_t StackSize;
        std::uint8_t DeletePending;
        std::uint32_t SectorSize;
        std::uint32_t AlignmentRequirement;
        std::uint8_t Reserved[0x20];
    };

    static_assert(offsetof(DEVICE_OBJECT, SectorSize) == 0x20);

    struct FILE_OBJECT
    {
        std::int16_t Type;
        std::uint8_t AccessFlags;
        std::uint8_t Flags;
        Address DeviceObject;
        Address FsContext;
        Address FsContext2;
        std::uint32_t FinalStatus;
        std::int64_t CurrentByteOffset;
        Address RelatedFileObject;
        Address CompletionContext;
        std::int32_t LockCount;
        KEVENT Lock;
        KEVENT Event;
    };

    // LARGE_INTEGER is 8-byte aligned on the Xbox's compiler too.
    static_assert(offsetof(FILE_OBJECT, CurrentByteOffset) == 0x18);
    static_assert(offsetof(FILE_OBJECT, Event) == 0x3C);
    static_assert(sizeof(FILE_OBJECT) == 0x50);

    // FILE_NETWORK_OPEN_INFORMATION, which NtQueryFullAttributesFile returns.
    struct FileNetworkOpenInformation
    {
        std::int64_t CreationTime;
        std::int64_t LastAccessTime;
        std::int64_t LastWriteTime;
        std::int64_t ChangeTime;
        std::int64_t AllocationSize;
        std::int64_t EndOfFile;
        std::uint32_t FileAttributes;
        std::uint32_t Reserved;
    };

    static_assert(sizeof(FileNetworkOpenInformation) == 0x38);

    struct FileBasicInformation
    {
        std::int64_t CreationTime;
        std::int64_t LastAccessTime;
        std::int64_t LastWriteTime;
        std::int64_t ChangeTime;
        std::uint32_t FileAttributes;
        std::uint32_t Reserved;
    };

    static_assert(sizeof(FileBasicInformation) == 0x28);

    struct FileStandardInformation
    {
        std::int64_t AllocationSize;
        std::int64_t EndOfFile;
        std::uint32_t NumberOfLinks;
        std::uint8_t DeletePending;
        std::uint8_t Directory;
        std::uint8_t Reserved[2];
    };

    static_assert(sizeof(FileStandardInformation) == 0x18);

    // FILE_DIRECTORY_INFORMATION, with the Xbox's 8-bit names.
    struct FileDirectoryInformation
    {
        std::uint32_t NextEntryOffset;
        std::uint32_t FileIndex;
        std::int64_t CreationTime;
        std::int64_t LastAccessTime;
        std::int64_t LastWriteTime;
        std::int64_t ChangeTime;
        std::int64_t EndOfFile;
        std::int64_t AllocationSize;
        std::uint32_t FileAttributes;
        std::uint32_t FileNameLength;
    };

    static_assert(sizeof(FileDirectoryInformation) == 0x40);

    struct FileFsSizeInformation
    {
        std::int64_t TotalAllocationUnits;
        std::int64_t AvailableAllocationUnits;
        std::uint32_t SectorsPerAllocationUnit;
        std::uint32_t BytesPerSector;
    };

    static_assert(sizeof(FileFsSizeInformation) == 0x18);

    struct FileFsFullSizeInformation
    {
        std::int64_t TotalAllocationUnits;
        std::int64_t CallerAvailableAllocationUnits;
        std::int64_t ActualAvailableAllocationUnits;
        std::uint32_t SectorsPerAllocationUnit;
        std::uint32_t BytesPerSector;
    };

    static_assert(sizeof(FileFsFullSizeInformation) == 0x20);

    struct PartitionInformation
    {
        std::int64_t StartingOffset;
        std::int64_t PartitionLength;
        std::uint32_t HiddenSectors;
        std::uint32_t PartitionNumber;
        std::uint8_t PartitionType;
        std::uint8_t BootIndicator;
        std::uint8_t RecognizedPartition;
        std::uint8_t RewritePartition;
    };

    static_assert(sizeof(PartitionInformation) == 0x20);

    struct DiskGeometry
    {
        std::int64_t Cylinders;
        std::uint32_t MediaType;
        std::uint32_t TracksPerCylinder;
        std::uint32_t SectorsPerTrack;
        std::uint32_t BytesPerSector;
    };

    static_assert(sizeof(DiskGeometry) == 0x18);
}
