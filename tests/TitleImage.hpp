#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

namespace bkrnl::tests
{
    // A small retail XBE built in memory, so tests run title code on the kernel without
    // game media. Code goes at the start of .text, the entry point; .data starts with the
    // kernel thunk table, for the imports in the order given.
    struct TitleImage
    {
        static constexpr bjit::guest::Address BaseAddress = 0x10000;
        static constexpr bjit::guest::Address TextAddress = 0x11000;
        static constexpr bjit::guest::Address DataAddress = 0x12000;
        static constexpr std::uint32_t SectionSize = 0x1000;

        static std::vector<std::byte> build(std::span<const std::uint8_t> code, std::initializer_list<std::uint32_t> imports, std::span<const std::byte> data = {});
    };
}
