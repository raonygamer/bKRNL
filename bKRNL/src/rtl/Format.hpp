#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstdint>
#include <string>

namespace bkrnl
{
    /// Reads a printf call's variadic arguments, 32 bits at a time, in order.
    class FormatArguments
    {
    public:
        /// @return The next 32 bits of the arguments.
        virtual std::uint32_t Next() = 0;

        /// Reads a 64-bit argument, such as a double or an I64 integer, low half first.
        ///
        /// @return The next 64 bits of the arguments.
        std::uint64_t Next64()
        {
            const std::uint64_t low = Next();
            return low | std::uint64_t(Next()) << 32;
        }

    protected:
        /// Not destroyed through this interface.
        ~FormatArguments() = default;
    };

    /// Formats as the Xbox kernel's printf family does, with the format string and the strings
    /// it refers to in title memory: the C conversions, the h, l, ll, I64 and w length
    /// modifiers, %S and %ws for wide strings, and %Z for a counted ANSI string.
    ///
    /// Wide characters past 0xFF come out as '?', a null string as "(null)", and %n writes
    /// nothing. An unknown conversion is copied as it is.
    ///
    /// @param format The format string's guest address, terminated.
    /// @param arguments The call's variadic arguments, read as the conversions need them.
    /// @return The text, in the title's 8-bit characters.
    std::string FormatTitleString(bjit::guest::Address format, FormatArguments& arguments);
}
