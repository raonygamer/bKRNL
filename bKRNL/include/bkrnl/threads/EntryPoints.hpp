#pragma once

#include <bjit/guest/Memory.hpp>

namespace bkrnl
{
    /// Where threads return from their start routine, which ends them with the routine's
    /// result.
    ///
    /// @note It lies in the flash ROM window, which titles never execute, below bJIT's own
    ///       addresses there.
    inline constexpr bjit::guest::Address ThreadReturnAddress = 0xFFFFFFE0;
    /// The DPC thread's start routine, in the flash ROM window like ThreadReturnAddress.
    inline constexpr bjit::guest::Address DPCThreadAddress = 0xFFFFFFD0;
}
