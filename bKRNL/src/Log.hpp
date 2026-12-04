#pragma once

#include <functional>
#include <string_view>
#include <utility>

namespace bkrnl
{
    // Where the kernel writes the title's debug output and its own diagnostics, a line at a
    // time. Thread-safe as far as the sink is.
    class Log
    {
    public:
        using Sink = std::function<void(std::string_view)>;

        explicit Log(Sink sink) noexcept :
            m_Sink(std::move(sink))
        {
        }

        void write(std::string_view line) const
        {
            if (m_Sink)
            {
                m_Sink(line);
            }
        }

    private:
        Sink m_Sink;
    };
}
