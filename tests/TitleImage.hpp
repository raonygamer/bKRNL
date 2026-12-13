#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

namespace bkrnl::tests
{
    /// A small retail XBE built in memory, so tests run title code on the kernel without
    /// game media.
    struct TitleImage
    {
        static constexpr bjit::guest::Address BaseAddress = 0x10000; ///< Where the image's headers load.
        static constexpr bjit::guest::Address TextAddress = 0x11000; ///< Where .text loads: the code and entry point.
        static constexpr bjit::guest::Address DataAddress = 0x12000; ///< Where .data loads: the thunk table, then the data.
        static constexpr std::uint32_t SectionSize = 0x1000;         ///< The size of each section, in the file and in memory.

        /// Builds the image's file.
        ///
        /// Code goes at the start of .text, the entry point; .data starts with the kernel thunk
        /// table, for the imports in the order given and ended by 0, and the data overlays it
        /// from the start of .data, so it must leave the thunk table room.
        ///
        /// @param code The title's code; past SectionSize it is cut short.
        /// @param imports The ordinals of the kernel exports it imports.
        /// @param data What .data holds; past SectionSize it is cut short.
        /// @return The XBE's bytes, for bjit::xbe::File.
        static std::vector<std::byte> Build(std::span<const std::uint8_t> code, std::initializer_list<std::uint32_t> imports, std::span<const std::byte> data = {});
    };
}
