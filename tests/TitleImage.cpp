#include "TitleImage.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace bkrnl::tests
{
    namespace
    {
        void put32(std::vector<std::byte>& file, std::size_t offset, std::uint32_t value)
        {
            std::memcpy(file.data() + offset, &value, sizeof(value));
        }

        void put16(std::vector<std::byte>& file, std::size_t offset, std::uint16_t value)
        {
            std::memcpy(file.data() + offset, &value, sizeof(value));
        }

        void putText(std::vector<std::byte>& file, std::size_t offset, std::string_view text)
        {
            std::memcpy(file.data() + offset, text.data(), text.size());
        }

        // Retail XBEs obscure the entry point and the thunk table address with these keys.
        constexpr std::uint32_t s_EntryKey = 0xA8FC57AB;
        constexpr std::uint32_t s_ThunkKey = 0x5B6D40B6;
    }

    std::vector<std::byte> TitleImage::build(std::span<const std::uint8_t> code, std::initializer_list<std::uint32_t> imports, std::span<const std::byte> data)
    {
        constexpr std::uint32_t headerSize = 0x400;
        constexpr std::uint32_t textOffset = 0x1000;
        constexpr std::uint32_t dataOffset = 0x2000;
        constexpr std::uint32_t certificate = 0x180;
        constexpr std::uint32_t sectionHeaders = 0x240;
        constexpr std::uint32_t names = 0x300;
        constexpr std::uint32_t libraries = 0x340;

        std::vector<std::byte> file(dataOffset + SectionSize);
        putText(file, 0, "XBEH");
        put32(file, 0x104, BaseAddress);
        put32(file, 0x108, headerSize);
        put32(file, 0x10C, DataAddress + SectionSize - BaseAddress);
        put32(file, 0x110, 0x178);
        put32(file, 0x118, BaseAddress + certificate);
        put32(file, 0x11C, 2);
        put32(file, 0x120, BaseAddress + sectionHeaders);
        put32(file, 0x128, TextAddress ^ s_EntryKey);
        put32(file, 0x130, 0x10000);
        put32(file, 0x158, DataAddress ^ s_ThunkKey);
        put32(file, 0x160, 1);
        put32(file, 0x164, BaseAddress + libraries);

        put32(file, certificate, 0x1D0);
        put32(file, certificate + 8, 0x4B524E4C);

        struct Section
        {
            std::uint32_t Flags;
            bjit::guest::Address Address;
            std::uint32_t Offset;
            std::string_view Name;
        };

        const Section sections[] = {
            { 0x06, TextAddress, textOffset, ".text" },
            { 0x03, DataAddress, dataOffset, ".data" },
        };
        std::uint32_t nameOffset = names;
        for (std::size_t i = 0; i < std::size(sections); i++)
        {
            const std::size_t header = sectionHeaders + i * 0x38;
            put32(file, header + 0x00, sections[i].Flags);
            put32(file, header + 0x04, sections[i].Address);
            put32(file, header + 0x08, SectionSize);
            put32(file, header + 0x0C, sections[i].Offset);
            put32(file, header + 0x10, SectionSize);
            put32(file, header + 0x14, BaseAddress + nameOffset);
            putText(file, nameOffset, sections[i].Name);
            nameOffset += static_cast<std::uint32_t>(sections[i].Name.size()) + 1;
        }

        putText(file, libraries, "XAPILIB");
        put16(file, libraries + 8, 1);
        put16(file, libraries + 12, 5849);

        std::memcpy(file.data() + textOffset, code.data(), std::min<std::size_t>(code.size(), SectionSize));
        std::memcpy(file.data() + dataOffset, data.data(), std::min<std::size_t>(data.size(), SectionSize));
        std::size_t thunk = dataOffset;
        for (const std::uint32_t ordinal : imports)
        {
            put32(file, thunk, 0x80000000 | ordinal);
            thunk += 4;
        }
        put32(file, thunk, 0);
        return file;
    }
}
