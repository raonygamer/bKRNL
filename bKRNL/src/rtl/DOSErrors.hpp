#pragma once

#include <cstdint>

namespace bkrnl
{
    // RtlNtStatusToDosError: the Win32 error XAPI reports for an NTSTATUS.
    std::uint32_t dosErrorOf(std::uint32_t status) noexcept;
}
