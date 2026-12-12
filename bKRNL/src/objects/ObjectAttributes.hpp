#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstdint>
#include <optional>
#include <string>

namespace bkrnl
{
    namespace layout
    {
        struct ANSI_STRING
        {
            std::uint16_t Length;
            std::uint16_t MaximumLength;
            bjit::guest::Address Buffer;
        };

        static_assert(sizeof(ANSI_STRING) == 8);

        // Lengths in bytes.
        struct UNICODE_STRING
        {
            std::uint16_t Length;
            std::uint16_t MaximumLength;
            bjit::guest::Address Buffer;
        };

        static_assert(sizeof(UNICODE_STRING) == 8);

        struct OBJECT_ATTRIBUTES
        {
            std::uint32_t RootDirectory;
            bjit::guest::Address ObjectName;
            std::uint32_t Attributes;
        };

        static_assert(sizeof(OBJECT_ATTRIBUTES) == 12);
    }

    // The text of a counted ANSI string in title memory.
    inline std::string readANSIString(bjit::guest::Address string)
    {
        const auto header = bjit::guest::Load<layout::ANSI_STRING>(string);
        return std::string(bjit::guest::ToPointer<const char>(header.Buffer), header.Length);
    }

    // The name in OBJECT_ATTRIBUTES, when there are attributes and they name something.
    inline std::optional<std::string> objectName(bjit::guest::Address attributes)
    {
        if (attributes == 0)
        {
            return std::nullopt;
        }
        const auto fields = bjit::guest::Load<layout::OBJECT_ATTRIBUTES>(attributes);
        if (fields.ObjectName == 0)
        {
            return std::nullopt;
        }
        return readANSIString(fields.ObjectName);
    }
}
