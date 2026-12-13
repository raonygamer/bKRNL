#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstdint>
#include <optional>
#include <string>

namespace bkrnl
{
    namespace layout
    {
        /// A counted string of 8-bit characters, as titles pass names.
        struct ANSI_STRING
        {
            std::uint16_t Length;        ///< The characters in Buffer, without a terminator.
            std::uint16_t MaximumLength; ///< The bytes Buffer can hold.
            bjit::guest::Address Buffer; ///< The characters.
        };

        static_assert(sizeof(ANSI_STRING) == 8);

        /// A counted string of UTF-16 characters.
        struct UNICODE_STRING
        {
            std::uint16_t Length;        ///< The bytes in Buffer, not the characters, without a terminator.
            std::uint16_t MaximumLength; ///< The bytes Buffer can hold.
            bjit::guest::Address Buffer; ///< The characters.
        };

        static_assert(sizeof(UNICODE_STRING) == 8);

        /// What titles pass to name an object they create or open.
        struct OBJECT_ATTRIBUTES
        {
            std::uint32_t RootDirectory;     ///< A handle the name is relative to, or 0.
            bjit::guest::Address ObjectName; ///< The name, an ANSI_STRING, or 0 for none.
            std::uint32_t Attributes;        ///< The OBJ_ flags.
        };

        static_assert(sizeof(OBJECT_ATTRIBUTES) == 12);
    }

    /// Reads a counted ANSI string in title memory.
    ///
    /// @param string The address of its ANSI_STRING.
    /// @return Its text, Length characters.
    inline std::string ReadANSIString(bjit::guest::Address string)
    {
        const auto header = bjit::guest::Load<layout::ANSI_STRING>(string);
        return std::string(bjit::guest::ToPointer<const char>(header.Buffer), header.Length);
    }

    /// Reads the name in OBJECT_ATTRIBUTES.
    ///
    /// @param attributes The address of the OBJECT_ATTRIBUTES, or 0.
    /// @return The name, or nothing when @p attributes is 0 or names nothing.
    inline std::optional<std::string> ObjectName(bjit::guest::Address attributes)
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
        return ReadANSIString(fields.ObjectName);
    }
}
