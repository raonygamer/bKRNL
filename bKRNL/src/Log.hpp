#pragma once

#include <bkrnl/Log.hpp>

#include <format>
#include <string_view>
#include <utility>

namespace bkrnl
{
    // Where the kernel writes the title's debug output and its own lines, by category.
    // Lines are only formatted for the categories that are on. Thread-safe as far as the
    // sink is.
    class Log
    {
    public:
        Log(LogSink sink, LogCategories categories) noexcept :
            m_Sink(std::move(sink)),
            m_Categories(m_Sink ? categories : 0)
        {
        }

        // The categories built in; see builtLogCategories.
        static constexpr LogCategories Built = (LogCategory::Debug | LogCategory::Diagnostics) | (BKRNL_LOGGING ? (LogCategory::Threads | LogCategory::Memory) | (LogCategory::Files | LogCategory::Sections) : 0u);

        bool enabled(LogCategory category) const noexcept
        {
            // A category built out folds to false where it is named, taking its lines.
            return (Built & static_cast<LogCategories>(category)) != 0 && (m_Categories & static_cast<LogCategories>(category)) != 0;
        }

        void write(LogCategory category, std::string_view line) const
        {
            if (enabled(category))
            {
                m_Sink(category, line);
            }
        }

        template <typename... Arguments>
        void print(LogCategory category, std::format_string<Arguments...> format, Arguments&&... arguments) const
        {
            if (enabled(category))
            {
                m_Sink(category, std::format(format, std::forward<Arguments>(arguments)...));
            }
        }

    private:
        LogSink m_Sink;
        LogCategories m_Categories;
    };
}
