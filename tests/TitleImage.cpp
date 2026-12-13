#include "TitleImage.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>

namespace bkrnl::tests
{
    namespace
    {
        /// Writes a 32-bit little-endian value into the file.
        ///
        /// @param file The file.
        /// @param offset Where in it.
        /// @param value The value.
        void Put32(std::vector<std::byte>& file, std::size_t offset, std::uint32_t value)
        {
            std::memcpy(file.data() + offset, &value, sizeof(value));
        }

        /// Writes a 16-bit little-endian value into the file.
        ///
        /// @param file The file.
        /// @param offset Where in it.
        /// @param value The value.
        void Put16(std::vector<std::byte>& file, std::size_t offset, std::uint16_t value)
        {
            std::memcpy(file.data() + offset, &value, sizeof(value));
        }

        /// Writes text into the file, without a terminator: the file is zeroed already.
        ///
        /// @param file The file.
        /// @param offset Where in it.
        /// @param text The text.
        void PutText(std::vector<std::byte>& file, std::size_t offset, std::string_view text)
        {
            std::memcpy(file.data() + offset, text.data(), text.size());
        }

        constexpr std::uint32_t EntryKey = 0xA8FC57AB; ///< The key retail XBEs obscure the entry point with.
        constexpr std::uint32_t ThunkKey = 0x5B6D40B6; ///< The key retail XBEs obscure the thunk table address with.
    }

    std::vector<std::byte> TitleImage::Build(std::span<const std::uint8_t> code, std::initializer_list<std::uint32_t> imports, std::span<const std::byte> data)
    {
        constexpr std::uint32_t HeaderSize = 0x400;
        constexpr std::uint32_t TextOffset = 0x1000;
        constexpr std::uint32_t DataOffset = 0x2000;
        constexpr std::uint32_t Certificate = 0x180;
        constexpr std::uint32_t SectionHeaders = 0x240;
        constexpr std::uint32_t Names = 0x300;
        constexpr std::uint32_t Libraries = 0x340;

        std::vector<std::byte> file(DataOffset + SectionSize);
        PutText(file, 0, "XBEH");
        Put32(file, 0x104, BaseAddress);
        Put32(file, 0x108, HeaderSize);
        Put32(file, 0x10C, DataAddress + SectionSize - BaseAddress);
        Put32(file, 0x110, 0x178);
        Put32(file, 0x118, BaseAddress + Certificate);
        Put32(file, 0x11C, 2);
        Put32(file, 0x120, BaseAddress + SectionHeaders);
        Put32(file, 0x128, TextAddress ^ EntryKey);
        Put32(file, 0x130, 0x10000);
        Put32(file, 0x158, DataAddress ^ ThunkKey);
        Put32(file, 0x160, 1);
        Put32(file, 0x164, BaseAddress + Libraries);

        Put32(file, Certificate, 0x1D0);
        Put32(file, Certificate + 8, 0x4B524E4C);

        struct Section
        {
            std::uint32_t Flags;
            bjit::guest::Address Address;
            std::uint32_t Offset;
            std::string_view Name;
        };

        const Section sections[] = {
            { 0x06, TextAddress, TextOffset, ".text" },
            { 0x03, DataAddress, DataOffset, ".data" },
        };
        std::uint32_t nameOffset = Names;
        for (std::size_t i = 0; i < std::size(sections); i++)
        {
            const std::size_t header = SectionHeaders + i * 0x38;
            Put32(file, header + 0x00, sections[i].Flags);
            Put32(file, header + 0x04, sections[i].Address);
            Put32(file, header + 0x08, SectionSize);
            Put32(file, header + 0x0C, sections[i].Offset);
            Put32(file, header + 0x10, SectionSize);
            Put32(file, header + 0x14, BaseAddress + nameOffset);
            PutText(file, nameOffset, sections[i].Name);
            nameOffset += static_cast<std::uint32_t>(sections[i].Name.size()) + 1;
        }

        PutText(file, Libraries, "XAPILIB");
        Put16(file, Libraries + 8, 1);
        Put16(file, Libraries + 12, 5849);

        std::memcpy(file.data() + TextOffset, code.data(), std::min<std::size_t>(code.size(), SectionSize));
        std::memcpy(file.data() + DataOffset, data.data(), std::min<std::size_t>(data.size(), SectionSize));
        std::size_t thunk = DataOffset;
        for (const std::uint32_t ordinal : imports)
        {
            Put32(file, thunk, 0x80000000 | ordinal);
            thunk += 4;
        }
        Put32(file, thunk, 0);
        return file;
    }
}
