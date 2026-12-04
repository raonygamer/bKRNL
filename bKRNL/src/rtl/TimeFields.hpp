#pragma once

#include <cstdint>
#include <optional>

namespace bkrnl
{
    // TIME_FIELDS: a calendar time, each field a 16-bit integer. Weekday counts from Sunday.
    struct TimeFields
    {
        std::int16_t Year;
        std::int16_t Month;
        std::int16_t Day;
        std::int16_t Hour;
        std::int16_t Minute;
        std::int16_t Second;
        std::int16_t Milliseconds;
        std::int16_t Weekday;
    };

    static_assert(sizeof(TimeFields) == 16);

    // Conversions between system time, in 100 ns units since 1601, and calendar fields, as
    // RtlTimeToTimeFields and RtlTimeFieldsToTime do.
    TimeFields timeFieldsOf(std::int64_t time) noexcept;
    // Nothing when a field is out of range. Weekday is ignored.
    std::optional<std::int64_t> timeOf(const TimeFields& fields) noexcept;
}
