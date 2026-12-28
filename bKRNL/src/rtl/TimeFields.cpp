#include <bkrnl/rtl/TimeFields.hpp>

#include <chrono>

namespace bkrnl
{
    namespace
    {
        /// System time's unit: 100 ns.
        using Ticks = std::chrono::duration<std::int64_t, std::ratio<1, 10000000>>;

        /// The day system time counts from: January 1, 1601.
        constexpr std::chrono::sys_days Epoch = std::chrono::sys_days{ std::chrono::year{ 1601 } / 1 / 1 };
    }

    TimeFields TimeFieldsOf(std::int64_t time) noexcept
    {
        using namespace std::chrono;
        const Ticks ticks{ time };
        const auto day = floor<days>(ticks);
        const year_month_day date{ Epoch + day };
        const hh_mm_ss clock{ duration_cast<milliseconds>(ticks - day) };
        return TimeFields{
            .Year = static_cast<std::int16_t>(int(date.year())),
            .Month = static_cast<std::int16_t>(unsigned(date.month())),
            .Day = static_cast<std::int16_t>(unsigned(date.day())),
            .Hour = static_cast<std::int16_t>(clock.hours().count()),
            .Minute = static_cast<std::int16_t>(clock.minutes().count()),
            .Second = static_cast<std::int16_t>(clock.seconds().count()),
            .Milliseconds = static_cast<std::int16_t>(clock.subseconds().count()),
            .Weekday = static_cast<std::int16_t>(weekday{ Epoch + day }.c_encoding()),
        };
    }

    std::optional<std::int64_t> TimeOf(const TimeFields& fields) noexcept
    {
        using namespace std::chrono;
        const year_month_day date{ year{ fields.Year }, month{ static_cast<unsigned>(fields.Month) }, day{ static_cast<unsigned>(fields.Day) } };
        if (fields.Year < 1601 || fields.Month < 1 || fields.Day < 1 || !date.ok() || fields.Hour < 0 || fields.Hour > 23 || fields.Minute < 0 || fields.Minute > 59 || fields.Second < 0 || fields.Second > 59 || fields.Milliseconds < 0 || fields.Milliseconds > 999)
        {
            return std::nullopt;
        }
        const auto sinceEpoch = sys_days{ date } - Epoch + hours{ fields.Hour } + minutes{ fields.Minute } + seconds{ fields.Second } + milliseconds{ fields.Milliseconds };
        return duration_cast<Ticks>(sinceEpoch).count();
    }
}
