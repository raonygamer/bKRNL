#include <bkrnl/rtl/DOSErrors.hpp>

#include <algorithm>
#include <array>
#include <utility>

namespace bkrnl
{
    namespace
    {
        /// The Win32 error for each NTSTATUS the kernel maps, sorted by status for binary
        /// search.
        constexpr auto Errors = std::to_array<std::pair<std::uint32_t, std::uint32_t>>({
            { 0x00000000, 0 },    // STATUS_SUCCESS
            { 0x00000102, 1460 }, // STATUS_TIMEOUT: ERROR_TIMEOUT
            { 0x00000103, 997 },  // STATUS_PENDING: ERROR_IO_PENDING
            { 0x40000000, 183 },  // STATUS_OBJECT_NAME_EXISTS: ERROR_ALREADY_EXISTS
            { 0x80000005, 234 },  // STATUS_BUFFER_OVERFLOW: ERROR_MORE_DATA
            { 0x80000006, 18 },   // STATUS_NO_MORE_FILES
            { 0xC0000001, 31 },   // STATUS_UNSUCCESSFUL: ERROR_GEN_FAILURE
            { 0xC0000002, 1 },    // STATUS_NOT_IMPLEMENTED: ERROR_INVALID_FUNCTION
            { 0xC0000003, 87 },   // STATUS_INVALID_INFO_CLASS: ERROR_INVALID_PARAMETER
            { 0xC0000004, 24 },   // STATUS_INFO_LENGTH_MISMATCH: ERROR_BAD_LENGTH
            { 0xC0000005, 998 },  // STATUS_ACCESS_VIOLATION: ERROR_NOACCESS
            { 0xC0000008, 6 },    // STATUS_INVALID_HANDLE
            { 0xC000000D, 87 },   // STATUS_INVALID_PARAMETER
            { 0xC000000F, 2 },    // STATUS_NO_SUCH_FILE: ERROR_FILE_NOT_FOUND
            { 0xC0000010, 1 },    // STATUS_INVALID_DEVICE_REQUEST: ERROR_INVALID_FUNCTION
            { 0xC0000011, 38 },   // STATUS_END_OF_FILE: ERROR_HANDLE_EOF
            { 0xC0000014, 1785 }, // STATUS_UNRECOGNIZED_MEDIA
            { 0xC0000017, 8 },    // STATUS_NO_MEMORY: ERROR_NOT_ENOUGH_MEMORY
            { 0xC0000018, 487 },  // STATUS_CONFLICTING_ADDRESSES: ERROR_INVALID_ADDRESS
            { 0xC000001A, 487 },  // STATUS_UNABLE_TO_FREE_VM
            { 0xC0000022, 5 },    // STATUS_ACCESS_DENIED
            { 0xC0000023, 122 },  // STATUS_BUFFER_TOO_SMALL: ERROR_INSUFFICIENT_BUFFER
            { 0xC0000024, 6 },    // STATUS_OBJECT_TYPE_MISMATCH: ERROR_INVALID_HANDLE
            { 0xC0000033, 123 },  // STATUS_OBJECT_NAME_INVALID: ERROR_INVALID_NAME
            { 0xC0000034, 2 },    // STATUS_OBJECT_NAME_NOT_FOUND: ERROR_FILE_NOT_FOUND
            { 0xC0000035, 183 },  // STATUS_OBJECT_NAME_COLLISION: ERROR_ALREADY_EXISTS
            { 0xC000003A, 3 },    // STATUS_OBJECT_PATH_NOT_FOUND: ERROR_PATH_NOT_FOUND
            { 0xC000003F, 23 },   // STATUS_CRC_ERROR
            { 0xC0000043, 32 },   // STATUS_SHARING_VIOLATION
            { 0xC0000045, 87 },   // STATUS_INVALID_PAGE_PROTECTION
            { 0xC0000046, 288 },  // STATUS_MUTANT_NOT_OWNED: ERROR_NOT_OWNER
            { 0xC0000047, 298 },  // STATUS_SEMAPHORE_LIMIT_EXCEEDED: ERROR_TOO_MANY_POSTS
            { 0xC000004A, 156 },  // STATUS_SUSPEND_COUNT_EXCEEDED: ERROR_SIGNAL_REFUSED
            { 0xC000004B, 1 },    // STATUS_THREAD_IS_TERMINATING
            { 0xC000007F, 112 },  // STATUS_DISK_FULL
            { 0xC000009A, 1450 }, // STATUS_INSUFFICIENT_RESOURCES: ERROR_NO_SYSTEM_RESOURCES
            { 0xC000009C, 23 },   // STATUS_DEVICE_DATA_ERROR: ERROR_CRC
            { 0xC000009F, 487 },  // STATUS_FREE_VM_NOT_AT_BASE
            { 0xC00000A0, 487 },  // STATUS_MEMORY_NOT_ALLOCATED
            { 0xC00000A2, 19 },   // STATUS_MEDIA_WRITE_PROTECTED: ERROR_WRITE_PROTECT
            { 0xC00000A3, 21 },   // STATUS_DEVICE_NOT_READY: ERROR_NOT_READY
            { 0xC00000BA, 5 },    // STATUS_FILE_IS_A_DIRECTORY: ERROR_ACCESS_DENIED
            { 0xC00000BB, 50 },   // STATUS_NOT_SUPPORTED
            { 0xC0000101, 145 },  // STATUS_DIRECTORY_NOT_EMPTY: ERROR_DIR_NOT_EMPTY
            { 0xC0000103, 267 },  // STATUS_NOT_A_DIRECTORY: ERROR_DIRECTORY
            { 0xC0000121, 5 },    // STATUS_CANNOT_DELETE: ERROR_ACCESS_DENIED
        });

        static_assert(std::ranges::is_sorted(Errors, {}, &std::pair<std::uint32_t, std::uint32_t>::first));

        /// ERROR_MR_MID_NOT_FOUND, which NT reports for statuses it has no error for.
        constexpr std::uint32_t NoMapping = 317;
    }

    std::uint32_t DOSErrorOf(std::uint32_t status) noexcept
    {
        const auto it = std::ranges::lower_bound(Errors, status, {}, &std::pair<std::uint32_t, std::uint32_t>::first);
        if (it != Errors.end() && it->first == status)
        {
            return it->second;
        }
        // A Win32 error carried in an NTSTATUS.
        if ((status & 0xFFFF0000) == 0xC0070000)
        {
            return status & 0xFFFF;
        }
        return NoMapping;
    }
}
