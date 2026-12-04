#pragma once

#include <cstdint>

namespace bkrnl
{
    // NTSTATUS values the kernel returns to the title.
    namespace status
    {
        constexpr std::uint32_t Success = 0x00000000;
        constexpr std::uint32_t Wait0 = 0x00000000;
        constexpr std::uint32_t Abandoned = 0x00000080;
        constexpr std::uint32_t UserAPC = 0x000000C0;
        constexpr std::uint32_t Alerted = 0x00000101;
        constexpr std::uint32_t Timeout = 0x00000102;
        constexpr std::uint32_t Pending = 0x00000103;
        constexpr std::uint32_t NoYieldPerformed = 0x40000024;
        constexpr std::uint32_t BufferOverflow = 0x80000005;
        constexpr std::uint32_t NoMoreFiles = 0x80000006;
        constexpr std::uint32_t Unsuccessful = 0xC0000001;
        constexpr std::uint32_t NotImplemented = 0xC0000002;
        constexpr std::uint32_t InvalidInfoClass = 0xC0000003;
        constexpr std::uint32_t InfoLengthMismatch = 0xC0000004;
        constexpr std::uint32_t InvalidHandle = 0xC0000008;
        constexpr std::uint32_t InvalidParameter = 0xC000000D;
        constexpr std::uint32_t NoSuchFile = 0xC000000F;
        constexpr std::uint32_t InvalidDeviceRequest = 0xC0000010;
        constexpr std::uint32_t EndOfFile = 0xC0000011;
        constexpr std::uint32_t NoMemory = 0xC0000017;
        constexpr std::uint32_t ConflictingAddresses = 0xC0000018;
        constexpr std::uint32_t UnableToFreeVM = 0xC000001A;
        constexpr std::uint32_t AccessDenied = 0xC0000022;
        constexpr std::uint32_t BufferTooSmall = 0xC0000023;
        constexpr std::uint32_t ObjectTypeMismatch = 0xC0000024;
        constexpr std::uint32_t ObjectNameInvalid = 0xC0000033;
        constexpr std::uint32_t ObjectNameNotFound = 0xC0000034;
        constexpr std::uint32_t ObjectNameCollision = 0xC0000035;
        constexpr std::uint32_t ObjectPathNotFound = 0xC000003A;
        constexpr std::uint32_t InvalidPageProtection = 0xC0000045;
        constexpr std::uint32_t MutantNotOwned = 0xC0000046;
        constexpr std::uint32_t SemaphoreLimitExceeded = 0xC0000047;
        constexpr std::uint32_t InsufficientResources = 0xC000009A;
        constexpr std::uint32_t FreeVMNotAtBase = 0xC000009F;
        constexpr std::uint32_t MemoryNotAllocated = 0xC00000A0;
        constexpr std::uint32_t FileIsADirectory = 0xC00000BA;
        constexpr std::uint32_t NotSupported = 0xC00000BB;
        constexpr std::uint32_t NotADirectory = 0xC0000103;
        constexpr std::uint32_t DirectoryNotEmpty = 0xC0000101;
        constexpr std::uint32_t MediaWriteProtected = 0xC00000A2;
        constexpr std::uint32_t DiskFull = 0xC000007F;
        constexpr std::uint32_t CannotDelete = 0xC0000121;
        constexpr std::uint32_t ThreadIsTerminating = 0xC000004B;

        constexpr bool isError(std::uint32_t status) noexcept
        {
            return status >= 0xC0000000;
        }
    }
}
