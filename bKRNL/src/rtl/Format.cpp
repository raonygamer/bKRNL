#include "rtl/Format.hpp"

#include "objects/ObjectAttributes.hpp"

#include <bit>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace bkrnl
{
    namespace
    {
        /// A conversion's length modifier.
        enum class Length : std::uint8_t
        {
            Default, ///< None: 32 bits.
            Short,   ///< h: 16 bits.
            Long,    ///< l: 32 bits, and wide characters and strings.
            LongLong ///< ll or I64: 64 bits.
        };

        /// Appends a terminated wide string from title memory, each character past 0xFF as
        /// '?'.
        ///
        /// @param out The text to append to.
        /// @param text The string's guest address.
        /// @param limit The most characters to append: the conversion's precision.
        void AppendWide(std::string& out, bjit::guest::Address text, std::size_t limit)
        {
            for (std::size_t i = 0; i < limit; i++)
            {
                const auto c = bjit::guest::Load<std::uint16_t>(text + static_cast<bjit::guest::Address>(i * 2));
                if (c == 0)
                {
                    break;
                }
                out.push_back(c < 0x100 ? static_cast<char>(c) : '?');
            }
        }

        /// Formats one value with the host's snprintf and the conversion's flags, width and
        /// precision.
        ///
        /// @tparam T The value's host type, which must match @p length and @p conversion.
        /// @param out The text to append to.
        /// @param spec The conversion's '%', flags, width and precision, any '*' resolved.
        /// @param length The host's length modifier for the value, such as "ll".
        /// @param conversion The conversion character.
        /// @param value The value.
        template <typename T>
        void AppendHost(std::string& out, std::string_view spec, const char* length, char conversion, T value)
        {
            char hostSpec[32];
            std::snprintf(hostSpec, sizeof(hostSpec), "%.*s%s%c", static_cast<int>(spec.size()), spec.data(), length, conversion);
            char buffer[128];
            const int written = std::snprintf(buffer, sizeof(buffer), hostSpec, value);
            if (written < 0)
            {
                return;
            }
            if (static_cast<std::size_t>(written) < sizeof(buffer))
            {
                out.append(buffer, static_cast<std::size_t>(written));
                return;
            }
            std::string large(static_cast<std::size_t>(written) + 1, '\0');
            std::snprintf(large.data(), large.size(), hostSpec, value);
            large.pop_back();
            out += large;
        }

        /// Appends a string conversion's text, padded with spaces to its width.
        ///
        /// @param out The text to append to.
        /// @param text The conversion's text.
        /// @param width The conversion's width.
        /// @param left Whether the '-' flag pads it on the right rather than the left.
        void AppendPadded(std::string& out, std::string_view text, int width, bool left)
        {
            const std::size_t padding = width > 0 && static_cast<std::size_t>(width) > text.size() ? width - text.size() : 0;
            if (!left)
            {
                out.append(padding, ' ');
            }
            out += text;
            if (left)
            {
                out.append(padding, ' ');
            }
        }
    }

    std::string FormatTitleString(bjit::guest::Address format, FormatArguments& arguments)
    {
        std::string out;
        const char* const text = bjit::guest::ToPointer<const char>(format);
        const std::size_t size = std::strlen(text);
        std::size_t i = 0;
        while (i < size)
        {
            if (text[i] != '%')
            {
                const char* const next = static_cast<const char*>(std::memchr(text + i, '%', size - i));
                const std::size_t end = next ? static_cast<std::size_t>(next - text) : size;
                out.append(text + i, end - i);
                i = end;
                continue;
            }
            // The host spec: '%', flags, width and precision, with '*' resolved.
            std::string spec = "%";
            i++;
            bool left = false;
            while (i < size && std::strchr("-+ #0", text[i]))
            {
                left |= text[i] == '-';
                spec.push_back(text[i++]);
            }
            int width = 0;
            if (i < size && text[i] == '*')
            {
                width = static_cast<std::int32_t>(arguments.Next());
                left |= width < 0;
                spec += std::to_string(width);
                i++;
            }
            while (i < size && text[i] >= '0' && text[i] <= '9')
            {
                width = width * 10 + (text[i] - '0');
                spec.push_back(text[i++]);
            }
            int precision = -1;
            if (i < size && text[i] == '.')
            {
                spec.push_back(text[i++]);
                precision = 0;
                if (i < size && text[i] == '*')
                {
                    precision = static_cast<std::int32_t>(arguments.Next());
                    spec += std::to_string(precision);
                    i++;
                }
                while (i < size && text[i] >= '0' && text[i] <= '9')
                {
                    precision = precision * 10 + (text[i] - '0');
                    spec.push_back(text[i++]);
                }
            }
            Length length = Length::Default;
            bool wide = false;
            while (i < size)
            {
                if (text[i] == 'h')
                {
                    length = Length::Short;
                    i++;
                }
                else if (text[i] == 'l')
                {
                    length = length == Length::Long ? Length::LongLong : Length::Long;
                    i++;
                }
                else if (text[i] == 'w')
                {
                    wide = true;
                    i++;
                }
                else if (i + 2 < size && text[i] == 'I' && text[i + 1] == '6' && text[i + 2] == '4')
                {
                    length = Length::LongLong;
                    i += 3;
                }
                else
                {
                    break;
                }
            }
            if (i >= size)
            {
                break;
            }
            const char conversion = text[i++];
            const std::size_t limit = precision >= 0 ? static_cast<std::size_t>(precision) : SIZE_MAX;
            switch (conversion)
            {
            case 'd':
            case 'i':
                if (length == Length::LongLong)
                {
                    AppendHost(out, spec, "ll", conversion, static_cast<long long>(arguments.Next64()));
                }
                else
                {
                    const auto value = static_cast<std::int32_t>(arguments.Next());
                    AppendHost(out, spec, "", conversion, length == Length::Short ? static_cast<std::int16_t>(value) : value);
                }
                break;
            case 'u':
            case 'x':
            case 'X':
            case 'o':
                if (length == Length::LongLong)
                {
                    AppendHost(out, spec, "ll", conversion, static_cast<unsigned long long>(arguments.Next64()));
                }
                else
                {
                    const std::uint32_t value = arguments.Next();
                    AppendHost(out, spec, "", conversion, length == Length::Short ? value & 0xFFFF : value);
                }
                break;
            case 'p':
                AppendHost(out, spec.size() > 1 ? spec : "%08", "", 'X', arguments.Next());
                break;
            case 'c':
            case 'C': {
                const std::uint32_t value = arguments.Next();
                const char c = (conversion == 'C' || wide || length == Length::Long) && value >= 0x100 ? '?' : static_cast<char>(value);
                AppendPadded(out, std::string_view(&c, 1), width, left);
                break;
            }
            case 's':
            case 'S': {
                const bjit::guest::Address string = arguments.Next();
                std::string value;
                if (string == 0)
                {
                    value = "(null)";
                }
                else if (conversion == 'S' || wide || length == Length::Long)
                {
                    AppendWide(value, string, limit);
                }
                else
                {
                    const char* const chars = bjit::guest::ToPointer<const char>(string);
                    value.assign(chars, strnlen(chars, limit));
                }
                AppendPadded(out, value, width, left);
                break;
            }
            case 'Z': {
                const bjit::guest::Address string = arguments.Next();
                AppendPadded(out, string == 0 ? "(null)" : ReadANSIString(string), width, left);
                break;
            }
            case 'e':
            case 'E':
            case 'f':
            case 'g':
            case 'G':
            case 'a':
            case 'A':
                AppendHost(out, spec, "", conversion, std::bit_cast<double>(arguments.Next64()));
                break;
            case 'n':
                arguments.Next();
                break;
            case '%':
                out.push_back('%');
                break;
            default:
                out.push_back('%');
                out.push_back(conversion);
                break;
            }
        }
        return out;
    }
}
