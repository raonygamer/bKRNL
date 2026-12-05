#pragma once

#include <bkrnl/Export.hpp>

#include <cstdint>
#include <functional>
#include <string_view>

namespace bkrnl
{
    // What the kernel tells of, each a bit of a LogCategories mask.
    enum class LogCategory : std::uint32_t
    {
        // The title's debug output, DbgPrint's.
        Debug = 1u << 0,
        // The kernel's own warnings, the title's unhandled exceptions and its shutdowns.
        Diagnostics = 1u << 1,
        // Threads the title starts and ends.
        Threads = 1u << 2,
        // Virtual and contiguous memory the title allocates and frees.
        Memory = 1u << 3,
        // Files and folders the title opens and creates, and those it cannot.
        Files = 1u << 4,
        // Image sections the title loads and unloads.
        Sections = 1u << 5,
    };

    using LogCategories = std::uint32_t;

    inline constexpr LogCategories AllLogCategories = 0x3F;

    constexpr LogCategories operator|(LogCategory a, LogCategory b) noexcept
    {
        return static_cast<LogCategories>(a) | static_cast<LogCategories>(b);
    }

    // The categories this build of bKRNL has: the title's debug output and the kernel's
    // diagnostics always, the others with the BKRNL_LOGGING build option, which only debug
    // builds have by default.
    BKRNL_API LogCategories builtLogCategories() noexcept;

    // Receives a line at a time, without a line end, on the thread that writes it.
    using LogSink = std::function<void(LogCategory category, std::string_view line)>;
}
