#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstdint>
#include <string>

namespace bkrnl
{
    // Reads a printf call's variadic arguments, 32 bits at a time, in order.
    class FormatArguments
    {
    public:
        virtual std::uint32_t next() = 0;

        std::uint64_t next64()
        {
            const std::uint64_t low = next();
            return low | std::uint64_t(next()) << 32;
        }

    protected:
        ~FormatArguments() = default;
    };

    // Formats as the Xbox kernel's printf family does, with the format string and the strings
    // it refers to in title memory: the C conversions, the h, l, ll, I64 and w length
    // modifiers, %S and %ws for wide strings, and %Z for a counted ANSI string.
    std::string formatTitleString(bjit::guest::Address format, FormatArguments& arguments);
}
