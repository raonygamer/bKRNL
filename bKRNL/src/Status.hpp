#pragma once

#include <cstdint>

namespace bkrnl
{
    /// The NTSTATUS values the kernel returns to the title, by their names without STATUS_.
    namespace status
    {
        constexpr std::uint32_t Success = 0x00000000;                ///< STATUS_SUCCESS: the call did what was asked.
        constexpr std::uint32_t Wait0 = 0x00000000;                  ///< STATUS_WAIT_0: the first object waited on was signalled; the Nth is Wait0 plus N.
        constexpr std::uint32_t Abandoned = 0x00000080;              ///< STATUS_ABANDONED_WAIT_0: the first object waited on is a mutant its owner ended without releasing; the Nth is Abandoned plus N.
        constexpr std::uint32_t UserAPC = 0x000000C0;                ///< STATUS_USER_APC: an alertable wait ended to deliver a user APC.
        constexpr std::uint32_t Alerted = 0x00000101;                ///< STATUS_ALERTED: an alertable wait ended because the thread was alerted.
        constexpr std::uint32_t Timeout = 0x00000102;                ///< STATUS_TIMEOUT: a wait ended at its deadline, nothing signalled.
        constexpr std::uint32_t Pending = 0x00000103;                ///< STATUS_PENDING: the request continues after the call returns.
        constexpr std::uint32_t NoYieldPerformed = 0x40000024;       ///< STATUS_NO_YIELD_PERFORMED: NtYieldExecution found no other thread ready.
        constexpr std::uint32_t BufferOverflow = 0x80000005;         ///< STATUS_BUFFER_OVERFLOW: the buffer took only part of the data.
        constexpr std::uint32_t NoMoreFiles = 0x80000006;            ///< STATUS_NO_MORE_FILES: a directory query has no further entry.
        constexpr std::uint32_t Unsuccessful = 0xC0000001;           ///< STATUS_UNSUCCESSFUL: the call failed for no more particular reason.
        constexpr std::uint32_t NotImplemented = 0xC0000002;         ///< STATUS_NOT_IMPLEMENTED: the kernel does not implement what was asked.
        constexpr std::uint32_t InvalidInfoClass = 0xC0000003;       ///< STATUS_INVALID_INFO_CLASS: the information class is not one the call knows.
        constexpr std::uint32_t InfoLengthMismatch = 0xC0000004;     ///< STATUS_INFO_LENGTH_MISMATCH: the buffer is the wrong size for the information class.
        constexpr std::uint32_t InvalidHandle = 0xC0000008;          ///< STATUS_INVALID_HANDLE: the handle names no object.
        constexpr std::uint32_t InvalidParameter = 0xC000000D;       ///< STATUS_INVALID_PARAMETER: an argument is out of its range.
        constexpr std::uint32_t NoSuchFile = 0xC000000F;             ///< STATUS_NO_SUCH_FILE: a directory query matched no entry.
        constexpr std::uint32_t InvalidDeviceRequest = 0xC0000010;   ///< STATUS_INVALID_DEVICE_REQUEST: the object does not take the request.
        constexpr std::uint32_t EndOfFile = 0xC0000011;              ///< STATUS_END_OF_FILE: a read starts at or past the file's end.
        constexpr std::uint32_t NoMemory = 0xC0000017;               ///< STATUS_NO_MEMORY: there is not enough memory or address space.
        constexpr std::uint32_t ConflictingAddresses = 0xC0000018;   ///< STATUS_CONFLICTING_ADDRESSES: the range asked for overlaps one in use.
        constexpr std::uint32_t UnableToFreeVM = 0xC000001A;         ///< STATUS_UNABLE_TO_FREE_VM: the range cannot be freed.
        constexpr std::uint32_t AccessDenied = 0xC0000022;           ///< STATUS_ACCESS_DENIED: the object does not allow the access asked for.
        constexpr std::uint32_t BufferTooSmall = 0xC0000023;         ///< STATUS_BUFFER_TOO_SMALL: the buffer cannot take any of the data.
        constexpr std::uint32_t ObjectTypeMismatch = 0xC0000024;     ///< STATUS_OBJECT_TYPE_MISMATCH: the handle names an object of another type.
        constexpr std::uint32_t ObjectNameInvalid = 0xC0000033;      ///< STATUS_OBJECT_NAME_INVALID: the name is not one the namespace can hold.
        constexpr std::uint32_t ObjectNameNotFound = 0xC0000034;     ///< STATUS_OBJECT_NAME_NOT_FOUND: nothing has the name.
        constexpr std::uint32_t ObjectNameCollision = 0xC0000035;    ///< STATUS_OBJECT_NAME_COLLISION: something already has the name.
        constexpr std::uint32_t ObjectPathNotFound = 0xC000003A;     ///< STATUS_OBJECT_PATH_NOT_FOUND: a directory on the path does not exist.
        constexpr std::uint32_t InvalidPageProtection = 0xC0000045;  ///< STATUS_INVALID_PAGE_PROTECTION: the protection is not one the call takes.
        constexpr std::uint32_t MutantNotOwned = 0xC0000046;         ///< STATUS_MUTANT_NOT_OWNED: the thread releases a mutant it does not own.
        constexpr std::uint32_t SemaphoreLimitExceeded = 0xC0000047; ///< STATUS_SEMAPHORE_LIMIT_EXCEEDED: the release would raise a semaphore past its limit.
        constexpr std::uint32_t InsufficientResources = 0xC000009A;  ///< STATUS_INSUFFICIENT_RESOURCES: the kernel lacks what the call needs, such as pool memory.
        constexpr std::uint32_t FreeVMNotAtBase = 0xC000009F;        ///< STATUS_FREE_VM_NOT_AT_BASE: a release of a whole allocation does not start at its base.
        constexpr std::uint32_t MemoryNotAllocated = 0xC00000A0;     ///< STATUS_MEMORY_NOT_ALLOCATED: the range is not allocated.
        constexpr std::uint32_t FileIsADirectory = 0xC00000BA;       ///< STATUS_FILE_IS_A_DIRECTORY: a file was asked for, and the name is a directory's.
        constexpr std::uint32_t NotSupported = 0xC00000BB;           ///< STATUS_NOT_SUPPORTED: the request is one the kernel does not support.
        constexpr std::uint32_t NotADirectory = 0xC0000103;          ///< STATUS_NOT_A_DIRECTORY: a directory was asked for, and the name is a file's.
        constexpr std::uint32_t DirectoryNotEmpty = 0xC0000101;      ///< STATUS_DIRECTORY_NOT_EMPTY: the directory to remove has entries.
        constexpr std::uint32_t MediaWriteProtected = 0xC00000A2;    ///< STATUS_MEDIA_WRITE_PROTECTED: the volume cannot be written.
        constexpr std::uint32_t DiskFull = 0xC000007F;               ///< STATUS_DISK_FULL: the volume has no space left.
        constexpr std::uint32_t CannotDelete = 0xC0000121;           ///< STATUS_CANNOT_DELETE: the file cannot be deleted.
        constexpr std::uint32_t ThreadIsTerminating = 0xC000004B;    ///< STATUS_THREAD_IS_TERMINATING: the thread is ending.

        /// Whether an NTSTATUS is an error: of severity 3, at 0xC0000000 or above.
        ///
        /// @param status The NTSTATUS.
        /// @return True for an error; false for success, information and warnings.
        constexpr bool IsError(std::uint32_t status) noexcept
        {
            return status >= 0xC0000000;
        }
    }
}
