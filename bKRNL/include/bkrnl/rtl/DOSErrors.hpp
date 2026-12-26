#pragma once

#include <bkrnl/Export.hpp>

#include <cstdint>

namespace bkrnl
{
    /// RtlNtStatusToDosError: the Win32 error XAPI reports for an NTSTATUS.
    ///
    /// @param status The NTSTATUS.
    /// @return Its Win32 error; the low 16 bits of a Win32 error carried in an NTSTATUS
    ///         (0xC007xxxx); ERROR_MR_MID_NOT_FOUND, 317, for a status without one.
    BKRNL_API std::uint32_t DOSErrorOf(std::uint32_t status) noexcept;
}
