#pragma once

#include <cstdint>

namespace bkrnl
{
    // NTSTATUS values the kernel returns to the title.
    namespace status
    {
        constexpr std::uint32_t Success = 0x00000000;
        constexpr std::uint32_t InvalidHandle = 0xC0000008;
        constexpr std::uint32_t InvalidParameter = 0xC000000D;
        constexpr std::uint32_t NoMemory = 0xC0000017;
        constexpr std::uint32_t InsufficientResources = 0xC000009A;
    }
}
