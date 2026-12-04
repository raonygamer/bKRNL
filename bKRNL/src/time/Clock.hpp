#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace bkrnl
{
    // Kernel time: system time in 100 ns units since 1601, as KeQuerySystemTime reports it,
    // and deadlines on the monotonic clock.
    namespace clock
    {
        using Deadline = std::chrono::steady_clock::time_point;

        // 100 ns intervals between 1601-01-01 and 1970-01-01.
        constexpr std::int64_t UnixEpochOffset = 116444736000000000;

        inline std::int64_t systemTime() noexcept
        {
            const auto sinceUnix = std::chrono::system_clock::now().time_since_epoch();
            return std::chrono::duration_cast<std::chrono::duration<std::int64_t, std::ratio<1, 10000000>>>(sinceUnix).count() + UnixEpochOffset;
        }

        // An NT timeout or due time: negative is relative, in 100 ns units; positive is an
        // absolute system time.
        inline Deadline deadlineFor(std::int64_t dueTime) noexcept
        {
            const auto now = std::chrono::steady_clock::now();
            const std::int64_t relative = dueTime < 0 ? -dueTime : std::max<std::int64_t>(dueTime - systemTime(), 0);
            return now + std::chrono::nanoseconds(relative) * 100;
        }
    }
}
