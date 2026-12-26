#pragma once

#include <bkrnl/Export.hpp>

#include <cstdint>
#include <optional>

namespace bkrnl
{
    /// TIME_FIELDS: a calendar time, each field a 16-bit integer.
    struct TimeFields
    {
        std::int16_t Year;         ///< The year, from 1601.
        std::int16_t Month;        ///< The month, 1 to 12.
        std::int16_t Day;          ///< The day of the month, from 1.
        std::int16_t Hour;         ///< The hour, 0 to 23.
        std::int16_t Minute;       ///< The minute, 0 to 59.
        std::int16_t Second;       ///< The second, 0 to 59.
        std::int16_t Milliseconds; ///< The millisecond, 0 to 999.
        std::int16_t Weekday;      ///< The day of the week, 0 for Sunday.
    };

    static_assert(sizeof(TimeFields) == 16);

    /// Converts system time to calendar fields, as RtlTimeToTimeFields does.
    ///
    /// @param time The system time, in 100 ns units since January 1, 1601.
    /// @return Its calendar fields, Weekday included.
    BKRNL_API TimeFields TimeFieldsOf(std::int64_t time) noexcept;
    /// Converts calendar fields to system time, as RtlTimeFieldsToTime does.
    ///
    /// @param fields The calendar fields; Weekday is ignored.
    /// @return The system time, in 100 ns units since January 1, 1601, or nothing when a
    ///         field is out of range or the date does not exist.
    BKRNL_API std::optional<std::int64_t> TimeOf(const TimeFields& fields) noexcept;
}
