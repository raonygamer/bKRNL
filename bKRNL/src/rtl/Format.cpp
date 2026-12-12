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
        enum class Length : std::uint8_t
        {
            Default,
            Short,
            Long,
            LongLong
        };

        void appendWide(std::string& out, bjit::guest::Address text, std::size_t limit)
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

        // Formats one host value with the conversion's flags, width and precision.
        template <typename T>
        void appendHost(std::string& out, std::string_view spec, const char* length, char conversion, T value)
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

        // Pads a string conversion to its width, honoring the '-' flag.
        void appendPadded(std::string& out, std::string_view text, int width, bool left)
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

    std::string formatTitleString(bjit::guest::Address format, FormatArguments& arguments)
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
                width = static_cast<std::int32_t>(arguments.next());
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
                    precision = static_cast<std::int32_t>(arguments.next());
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
                    appendHost(out, spec, "ll", conversion, static_cast<long long>(arguments.next64()));
                }
                else
                {
                    const auto value = static_cast<std::int32_t>(arguments.next());
                    appendHost(out, spec, "", conversion, length == Length::Short ? static_cast<std::int16_t>(value) : value);
                }
                break;
            case 'u':
            case 'x':
            case 'X':
            case 'o':
                if (length == Length::LongLong)
                {
                    appendHost(out, spec, "ll", conversion, static_cast<unsigned long long>(arguments.next64()));
                }
                else
                {
                    const std::uint32_t value = arguments.next();
                    appendHost(out, spec, "", conversion, length == Length::Short ? value & 0xFFFF : value);
                }
                break;
            case 'p':
                appendHost(out, spec.size() > 1 ? spec : "%08", "", 'X', arguments.next());
                break;
            case 'c':
            case 'C': {
                const std::uint32_t value = arguments.next();
                const char c = (conversion == 'C' || wide || length == Length::Long) && value >= 0x100 ? '?' : static_cast<char>(value);
                appendPadded(out, std::string_view(&c, 1), width, left);
                break;
            }
            case 's':
            case 'S': {
                const bjit::guest::Address string = arguments.next();
                std::string value;
                if (string == 0)
                {
                    value = "(null)";
                }
                else if (conversion == 'S' || wide || length == Length::Long)
                {
                    appendWide(value, string, limit);
                }
                else
                {
                    const char* const chars = bjit::guest::ToPointer<const char>(string);
                    value.assign(chars, strnlen(chars, limit));
                }
                appendPadded(out, value, width, left);
                break;
            }
            case 'Z': {
                const bjit::guest::Address string = arguments.next();
                appendPadded(out, string == 0 ? "(null)" : readANSIString(string), width, left);
                break;
            }
            case 'e':
            case 'E':
            case 'f':
            case 'g':
            case 'G':
            case 'a':
            case 'A':
                appendHost(out, spec, "", conversion, std::bit_cast<double>(arguments.next64()));
                break;
            case 'n':
                arguments.next();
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
