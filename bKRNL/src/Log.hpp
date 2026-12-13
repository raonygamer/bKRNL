#pragma once

#include <bkrnl/Log.hpp>

#include <atomic>
#include <format>
#include <string_view>
#include <utility>

namespace bkrnl
{
    /// Where the kernel writes the title's debug output and its own lines, by category.
    ///
    /// Lines are only formatted for the categories that are on, which may change while the
    /// title runs.
    ///
    /// @note Thread-safe as far as the sink is.
    class Log
    {
    public:
        /// Makes a log that sends the categories given to a sink.
        ///
        /// @param lineSink Receives the lines; without one, no category is on.
        /// @param enabledCategories The categories on from the start.
        Log(LogSink lineSink, LogCategories enabledCategories) noexcept :
            sink(std::move(lineSink)),
            categories(sink ? enabledCategories : 0)
        {
        }

        /// Turns the categories given on and the others off, from now on; without a sink,
        /// none.
        ///
        /// @param enabledCategories The categories to turn on.
        void SetCategories(LogCategories enabledCategories) noexcept
        {
            categories.store(sink ? enabledCategories : 0, std::memory_order_relaxed);
        }

        /// The categories built in; see GetBuiltLogCategories.
        static constexpr LogCategories Built = (LogCategory::Debug | LogCategory::Diagnostics) | (BKRNL_LOGGING ? (LogCategory::Threads | LogCategory::Memory) | (LogCategory::Files | LogCategory::Sections) : 0u);

        /// Whether a category's lines reach the sink: whether it is built in and on.
        ///
        /// @param category The category.
        /// @return True where it is.
        bool IsEnabled(LogCategory category) const noexcept
        {
            // A category built out folds to false where it is named, taking its lines.
            return (Built & static_cast<LogCategories>(category)) != 0 && (categories.load(std::memory_order_relaxed) & static_cast<LogCategories>(category)) != 0;
        }

        /// Sends a line to the sink, where its category is enabled.
        ///
        /// @param category The line's category.
        /// @param line The line, without a line end.
        void Write(LogCategory category, std::string_view line) const
        {
            if (IsEnabled(category))
            {
                sink(category, line);
            }
        }

        /// Formats a line and sends it to the sink, where its category is enabled; the line is
        /// only formatted where it is.
        ///
        /// @tparam Arguments The arguments' types.
        /// @param category The line's category.
        /// @param format The line's std::format string, without a line end.
        /// @param arguments The values it formats.
        template <typename... Arguments>
        void Print(LogCategory category, std::format_string<Arguments...> format, Arguments&&... arguments) const
        {
            if (IsEnabled(category))
            {
                sink(category, std::format(format, std::forward<Arguments>(arguments)...));
            }
        }

    private:
        LogSink sink;                          ///< Receives the lines, or is empty.
        std::atomic<LogCategories> categories; ///< The categories on, none without a sink.
    };
}
