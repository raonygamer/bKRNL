#pragma once

#include <bkrnl/Export.hpp>

#include <cstdint>
#include <functional>
#include <string_view>

namespace bkrnl
{
    /// What the kernel tells of, each a bit of a LogCategories mask.
    enum class LogCategory : std::uint32_t
    {
        Debug = 1u << 0, ///< The title's debug output, DbgPrint's.
        /// The kernel's own warnings, the title's unhandled exceptions and its shutdowns.
        Diagnostics = 1u << 1,
        Threads = 1u << 2, ///< Threads the title starts and ends.
        Memory = 1u << 3,  ///< Virtual and contiguous memory the title allocates and frees.
        /// Files and folders the title opens and creates, and those it cannot.
        Files = 1u << 4,
        Sections = 1u << 5, ///< Image sections the title loads and unloads.
    };

    /// A set of LogCategory bits.
    using LogCategories = std::uint32_t;

    /// Every LogCategory.
    inline constexpr LogCategories AllLogCategories = 0x3F;

    /// Makes a mask of two categories.
    ///
    /// @param a One category.
    /// @param b The other.
    /// @return The mask with both.
    constexpr LogCategories operator|(LogCategory a, LogCategory b) noexcept
    {
        return static_cast<LogCategories>(a) | static_cast<LogCategories>(b);
    }

    /// The categories this build of bKRNL has: the title's debug output and the kernel's
    /// diagnostics always, the others with the BKRNL_LOGGING build option, which only debug
    /// builds have by default.
    ///
    /// @return The categories built in.
    BKRNL_API LogCategories GetBuiltLogCategories() noexcept;

    /// Receives the log a line at a time, without a line end, with the line's category, on
    /// the thread that writes it.
    using LogSink = std::function<void(LogCategory category, std::string_view line)>;
}
