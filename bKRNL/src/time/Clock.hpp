#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace bkrnl
{
    /// Kernel time: system time in 100 ns units since 1601, as KeQuerySystemTime reports it,
    /// and deadlines on the monotonic clock.
    namespace clock
    {
        /// When a wait or a timer ends, on the host's monotonic clock.
        using Deadline = std::chrono::steady_clock::time_point;

        /// The 100 ns intervals between 1601-01-01 and 1970-01-01.
        constexpr std::int64_t UnixEpochOffset = 116444736000000000;

        /// Reads the system time from the host's wall clock.
        ///
        /// @return The time in 100 ns units since 1601-01-01, as KeQuerySystemTime reports it.
        inline std::int64_t GetSystemTime() noexcept
        {
            const auto sinceUnix = std::chrono::system_clock::now().time_since_epoch();
            return std::chrono::duration_cast<std::chrono::duration<std::int64_t, std::ratio<1, 10000000>>>(sinceUnix).count() + UnixEpochOffset;
        }

        /// Converts an NT timeout or due time to a deadline on the monotonic clock.
        ///
        /// @param dueTime Negative for an interval from now, in 100 ns units; otherwise an
        ///        absolute system time, which is now where it has passed.
        /// @return When the time comes.
        inline Deadline DeadlineFor(std::int64_t dueTime) noexcept
        {
            const auto now = std::chrono::steady_clock::now();
            const std::int64_t relative = dueTime < 0 ? -dueTime : std::max<std::int64_t>(dueTime - GetSystemTime(), 0);
            return now + std::chrono::nanoseconds(relative) * 100;
        }
    }
}
