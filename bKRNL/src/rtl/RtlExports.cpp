#include "rtl/RtlExports.hpp"

#include "Status.hpp"
#include "dispatch/DispatcherLayout.hpp"
#include "objects/ObjectAttributes.hpp"
#include "rtl/Format.hpp"
#include <bkrnl/rtl/DOSErrors.hpp>
#include <bkrnl/rtl/TimeFields.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>

namespace bkrnl
{
    namespace layout
    {
        /// RTL_CRITICAL_SECTION: a synchronization event, then the lock state.
        struct CriticalSection
        {
            /// The synchronization event a thread waits on for the lock, which the owner
            /// sets as it leaves, for one waiter.
            DispatcherHeader Event;
            /// -1 when free; else counts the threads that want the lock beyond the first,
            /// the owner's recursions included.
            std::int32_t LockCount;
            std::int32_t RecursionCount; ///< The times the owner has entered and not left.
            Address OwningThread;        ///< The owner's ETHREAD, or 0 when free.
        };

        static_assert(offsetof(CriticalSection, LockCount) == 0x10);
        static_assert(sizeof(CriticalSection) == 0x1C);
    }

    namespace
    {
        /// The export ordinals of the functions bound here, by the kernel's names for them.
        namespace ordinal
        {
            constexpr std::uint32_t DbgPrint = 8;                       ///< DbgPrint's export ordinal.
            constexpr std::uint32_t RtlAnsiStringToUnicodeString = 260; ///< RtlAnsiStringToUnicodeString's export ordinal.
            constexpr std::uint32_t RtlCompareMemoryUlong = 269;        ///< RtlCompareMemoryUlong's export ordinal.
            constexpr std::uint32_t RtlEnterCriticalSection = 277;      ///< RtlEnterCriticalSection's export ordinal.
            constexpr std::uint32_t RtlEqualString = 279;               ///< RtlEqualString's export ordinal.
            constexpr std::uint32_t RtlInitAnsiString = 289;            ///< RtlInitAnsiString's export ordinal.
            constexpr std::uint32_t RtlInitializeCriticalSection = 291; ///< RtlInitializeCriticalSection's export ordinal.
            constexpr std::uint32_t RtlLeaveCriticalSection = 294;      ///< RtlLeaveCriticalSection's export ordinal.
            constexpr std::uint32_t RtlNtStatusToDosError = 301;        ///< RtlNtStatusToDosError's export ordinal.
            constexpr std::uint32_t RtlTimeFieldsToTime = 304;          ///< RtlTimeFieldsToTime's export ordinal.
            constexpr std::uint32_t RtlTimeToTimeFields = 305;          ///< RtlTimeToTimeFields's export ordinal.
            constexpr std::uint32_t RtlTryEnterCriticalSection = 306;   ///< RtlTryEnterCriticalSection's export ordinal.
            constexpr std::uint32_t RtlUnicodeStringToAnsiString = 308; ///< RtlUnicodeStringToAnsiString's export ordinal.
        }

        /// @param section A critical section's guest address.
        /// @return Its LockCount, for atomic updates.
        std::atomic_ref<std::int32_t> LockCountOf(bjit::guest::Address section)
        {
            return std::atomic_ref(*bjit::guest::ToPointer<std::int32_t>(section + static_cast<bjit::guest::Address>(offsetof(layout::CriticalSection, LockCount))));
        }

        /// @param section A critical section's guest address.
        /// @return The guest address of its RecursionCount.
        bjit::guest::Address RecursionCountOf(bjit::guest::Address section)
        {
            return section + static_cast<bjit::guest::Address>(offsetof(layout::CriticalSection, RecursionCount));
        }

        /// @param section A critical section's guest address.
        /// @return The guest address of its OwningThread.
        bjit::guest::Address OwningThreadOf(bjit::guest::Address section)
        {
            return section + static_cast<bjit::guest::Address>(offsetof(layout::CriticalSection, OwningThread));
        }

        /// Reads a BOOLEAN argument, which the title passes in the low byte of its 32 bits.
        ///
        /// @param boolean The argument's 32 bits.
        /// @return Whether its low byte is nonzero.
        bool IsTrue(std::uint32_t boolean) noexcept
        {
            return (boolean & 0xFF) != 0;
        }

        /// Reads DbgPrint's variadic arguments, which follow the format on the stack.
        class StackArguments final : public FormatArguments
        {
        public:
            /// Reads a call's arguments from one on.
            ///
            /// @param callFrame The call, which must outlive the reader.
            /// @param first The index of the first variadic argument.
            StackArguments(const bjit::guest::CallFrame& callFrame, std::uint32_t first) noexcept :
                frame(callFrame),
                next(first)
            {
            }

            std::uint32_t Next() override
            {
                return frame.GetArgument(next++);
            }

        private:
            const bjit::guest::CallFrame& frame; ///< The call whose arguments are read.
            std::uint32_t next;                  ///< The index of the argument Next reads.
        };
    }

    void RtlExports::EnterCriticalSection(bjit::guest::Address section)
    {
        const bjit::guest::Address thread = threads.GetCurrent()->GetETHREAD();
        if (LockCountOf(section).fetch_add(1, std::memory_order_acquire) != -1)
        {
            if (bjit::guest::Load<bjit::guest::Address>(OwningThreadOf(section)) == thread)
            {
                bjit::guest::Store(RecursionCountOf(section), bjit::guest::Load<std::int32_t>(RecursionCountOf(section)) + 1);
                return;
            }
            // The owner sets the event as it leaves, for one waiter.
            const bjit::guest::Address event = section;
            dispatcher.Wait(threads.GetCurrent()->Wait, std::span(&event, 1), false, std::nullopt, nullptr);
        }
        bjit::guest::Store(OwningThreadOf(section), thread);
        bjit::guest::Store<std::int32_t>(RecursionCountOf(section), 1);
    }

    void RtlExports::LeaveCriticalSection(bjit::guest::Address section)
    {
        const auto recursion = bjit::guest::Load<std::int32_t>(RecursionCountOf(section)) - 1;
        bjit::guest::Store(RecursionCountOf(section), recursion);
        if (recursion != 0)
        {
            LockCountOf(section).fetch_sub(1, std::memory_order_relaxed);
            return;
        }
        bjit::guest::Store<bjit::guest::Address>(OwningThreadOf(section), 0);
        if (LockCountOf(section).fetch_sub(1, std::memory_order_release) > 0)
        {
            dispatcher.SetEvent(section);
        }
    }

    std::uint32_t RtlExports::ANSIToUnicode(bjit::guest::Address destination, bjit::guest::Address source, bool allocate)
    {
        const auto from = bjit::guest::Load<layout::ANSI_STRING>(source);
        auto to = bjit::guest::Load<layout::UNICODE_STRING>(destination);
        const std::uint32_t bytes = std::uint32_t(from.Length) * 2;
        if (bytes + 2 > 0xFFFF)
        {
            return status::InvalidParameter;
        }
        if (allocate)
        {
            to.MaximumLength = static_cast<std::uint16_t>(bytes + 2);
            to.Buffer = pool.Allocate(to.MaximumLength);
            if (to.Buffer == 0)
            {
                return status::NoMemory;
            }
        }
        else if (to.MaximumLength < bytes)
        {
            return status::BufferOverflow;
        }
        const auto* chars = bjit::guest::ToPointer<const std::uint8_t>(from.Buffer);
        for (std::uint32_t i = 0; i < from.Length; i++)
        {
            bjit::guest::Store<std::uint16_t>(to.Buffer + i * 2, chars[i]);
        }
        if (to.MaximumLength >= bytes + 2)
        {
            bjit::guest::Store<std::uint16_t>(to.Buffer + bytes, 0);
        }
        to.Length = static_cast<std::uint16_t>(bytes);
        bjit::guest::Store(destination, to);
        return status::Success;
    }

    std::uint32_t RtlExports::UnicodeToANSI(bjit::guest::Address destination, bjit::guest::Address source, bool allocate)
    {
        const auto from = bjit::guest::Load<layout::UNICODE_STRING>(source);
        auto to = bjit::guest::Load<layout::ANSI_STRING>(destination);
        std::uint32_t length = from.Length / 2;
        std::uint32_t result = status::Success;
        if (allocate)
        {
            to.MaximumLength = static_cast<std::uint16_t>(length + 1);
            to.Buffer = pool.Allocate(to.MaximumLength);
            if (to.Buffer == 0)
            {
                return status::NoMemory;
            }
        }
        else if (to.MaximumLength <= length)
        {
            // As much as fits, terminated, like NT.
            if (to.MaximumLength == 0)
            {
                return status::BufferOverflow;
            }
            length = to.MaximumLength - 1u;
            result = status::BufferOverflow;
        }
        auto* chars = bjit::guest::ToPointer<std::uint8_t>(to.Buffer);
        for (std::uint32_t i = 0; i < length; i++)
        {
            const auto c = bjit::guest::Load<std::uint16_t>(from.Buffer + i * 2);
            chars[i] = c < 0x100 ? static_cast<std::uint8_t>(c) : '?';
        }
        chars[length] = 0;
        bjit::guest::WriteMarks::Note(to.Buffer, length + 1);
        to.Length = static_cast<std::uint16_t>(length);
        bjit::guest::Store(destination, to);
        return result;
    }

    void RtlExports::Bind(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        // VOID RtlInitializeCriticalSection(PRTL_CRITICAL_SECTION CriticalSection)
        exports.Bind(ordinal::RtlInitializeCriticalSection, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            const bjit::guest::Address section = frame.GetArgument(0);
            const bjit::guest::Address waitList = section + static_cast<bjit::guest::Address>(offsetof(layout::DispatcherHeader, WaitListHead));
            bjit::guest::Store(section, layout::CriticalSection{
                                            .Event = { static_cast<std::uint8_t>(layout::DispatcherType::SynchronizationEvent), 0, sizeof(layout::KEVENT) / 4, 0, 0, { waitList, waitList } },
                                            .LockCount = -1,
                                            .RecursionCount = 0,
                                            .OwningThread = 0,
                                        });
        });
        // VOID RtlEnterCriticalSection(PRTL_CRITICAL_SECTION CriticalSection)
        exports.Bind(ordinal::RtlEnterCriticalSection, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            EnterCriticalSection(frame.GetArgument(0));
        });
        // VOID RtlLeaveCriticalSection(PRTL_CRITICAL_SECTION CriticalSection)
        exports.Bind(ordinal::RtlLeaveCriticalSection, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            LeaveCriticalSection(frame.GetArgument(0));
        });
        // BOOLEAN RtlTryEnterCriticalSection(PRTL_CRITICAL_SECTION CriticalSection)
        exports.Bind(ordinal::RtlTryEnterCriticalSection, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::guest::Address section = frame.GetArgument(0);
            const bjit::guest::Address thread = threads.GetCurrent()->GetETHREAD();
            std::int32_t expected = -1;
            if (LockCountOf(section).compare_exchange_strong(expected, 0, std::memory_order_acquire))
            {
                bjit::guest::Store(OwningThreadOf(section), thread);
                bjit::guest::Store<std::int32_t>(RecursionCountOf(section), 1);
                frame.SetResult(1);
            }
            else if (bjit::guest::Load<bjit::guest::Address>(OwningThreadOf(section)) == thread)
            {
                LockCountOf(section).fetch_add(1, std::memory_order_relaxed);
                bjit::guest::Store(RecursionCountOf(section), bjit::guest::Load<std::int32_t>(RecursionCountOf(section)) + 1);
                frame.SetResult(1);
            }
            else
            {
                frame.SetResult(0);
            }
        });

        // VOID RtlInitAnsiString(PANSI_STRING DestinationString, PCSZ SourceString)
        exports.Bind(ordinal::RtlInitAnsiString, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            const bjit::guest::Address source = frame.GetArgument(1);
            layout::ANSI_STRING string{ 0, 0, source };
            if (source != 0)
            {
                const std::size_t length = std::min<std::size_t>(std::strlen(bjit::guest::ToPointer<const char>(source)), 0xFFFE);
                string.Length = static_cast<std::uint16_t>(length);
                string.MaximumLength = static_cast<std::uint16_t>(length + 1);
            }
            bjit::guest::Store(frame.GetArgument(0), string);
        });
        // BOOLEAN RtlEqualString(PSTRING String1, PSTRING String2, BOOLEAN CaseInSensitive)
        exports.Bind(ordinal::RtlEqualString, CallingConvention::Stdcall, 3, [](CallFrame& frame)
        {
            const auto first = bjit::guest::Load<layout::ANSI_STRING>(frame.GetArgument(0));
            const auto second = bjit::guest::Load<layout::ANSI_STRING>(frame.GetArgument(1));
            if (first.Length != second.Length)
            {
                frame.SetResult(0);
                return;
            }
            const auto* a = bjit::guest::ToPointer<const unsigned char>(first.Buffer);
            const auto* b = bjit::guest::ToPointer<const unsigned char>(second.Buffer);
            if (!IsTrue(frame.GetArgument(2)))
            {
                frame.SetResult(std::memcmp(a, b, first.Length) == 0 ? 1 : 0);
                return;
            }
            const auto upper = [](unsigned char c)
            {
                return c >= 'a' && c <= 'z' ? c - 32 : c;
            };
            const bool equal = std::equal(a, a + first.Length, b, [&](unsigned char x, unsigned char y)
            {
                return upper(x) == upper(y);
            });
            frame.SetResult(equal ? 1 : 0);
        });
        exports.Bind(ordinal::RtlAnsiStringToUnicodeString, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            frame.SetResult(ANSIToUnicode(frame.GetArgument(0), frame.GetArgument(1), IsTrue(frame.GetArgument(2))));
        });
        exports.Bind(ordinal::RtlUnicodeStringToAnsiString, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            frame.SetResult(UnicodeToANSI(frame.GetArgument(0), frame.GetArgument(1), IsTrue(frame.GetArgument(2))));
        });

        // SIZE_T RtlCompareMemoryUlong(PVOID Source, SIZE_T Length, ULONG Pattern): the bytes
        // that match, counted in whole ULONGs.
        exports.Bind(ordinal::RtlCompareMemoryUlong, CallingConvention::Stdcall, 3, [](CallFrame& frame)
        {
            const bjit::guest::Address source = frame.GetArgument(0);
            const std::uint32_t count = frame.GetArgument(1) / 4;
            const std::uint32_t pattern = frame.GetArgument(2);
            std::uint32_t matched = 0;
            while (matched < count && bjit::guest::Load<std::uint32_t>(source + matched * 4) == pattern)
            {
                matched++;
            }
            frame.SetResult(matched * 4);
        });
        // ULONG RtlNtStatusToDosError(NTSTATUS Status)
        exports.Bind(ordinal::RtlNtStatusToDosError, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            frame.SetResult(DOSErrorOf(frame.GetArgument(0)));
        });

        // BOOLEAN RtlTimeFieldsToTime(PTIME_FIELDS TimeFields, PLARGE_INTEGER Time)
        exports.Bind(ordinal::RtlTimeFieldsToTime, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            const auto time = TimeOf(bjit::guest::Load<TimeFields>(frame.GetArgument(0)));
            if (time)
            {
                bjit::guest::Store(frame.GetArgument(1), *time);
            }
            frame.SetResult(time ? 1 : 0);
        });
        // VOID RtlTimeToTimeFields(PLARGE_INTEGER Time, PTIME_FIELDS TimeFields)
        exports.Bind(ordinal::RtlTimeToTimeFields, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            bjit::guest::Store(frame.GetArgument(1), TimeFieldsOf(bjit::guest::Load<std::int64_t>(frame.GetArgument(0))));
        });

        // ULONG DbgPrint(PCH Format, ...)
        exports.Bind(ordinal::DbgPrint, CallingConvention::Cdecl, 1, [this](CallFrame& frame)
        {
            StackArguments arguments(frame, 1);
            std::string text = FormatTitleString(frame.GetArgument(0), arguments);
            while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
            {
                text.pop_back();
            }
            log.Write(LogCategory::Debug, text);
            frame.SetResult(status::Success);
        });
    }
}
