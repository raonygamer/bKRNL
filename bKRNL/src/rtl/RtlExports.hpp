#pragma once

#include "Log.hpp"
#include "dispatch/Dispatcher.hpp"
#include "exports/ExportTable.hpp"
#include "memory/Pool.hpp"
#include "threads/ThreadManager.hpp"

namespace bkrnl
{
    /// The runtime library exports: critical sections, counted strings, memory and time
    /// helpers, status conversion and debug output.
    class RtlExports
    {
    public:
        /// Makes the exports over the kernel's parts, which must outlive it.
        ///
        /// @param kernelDispatcher Waits on and sets critical sections' events.
        /// @param threadManager Finds the calling thread, which owns the critical sections it
        ///        enters.
        /// @param kernelPool Holds the buffers of the strings the conversions allocate.
        /// @param logSink Receives DbgPrint's output, as LogCategory::Debug.
        RtlExports(Dispatcher& kernelDispatcher, ThreadManager& threadManager, Pool& kernelPool, const Log& logSink) noexcept :
            dispatcher(kernelDispatcher),
            threads(threadManager),
            pool(kernelPool),
            log(logSink)
        {
        }

        /// Binds the exports.
        ///
        /// @param exports The table to bind them in.
        void Bind(ExportTable& exports);

    private:
        /// RtlEnterCriticalSection: takes the critical section for the calling thread, again
        /// where it owns it already, else waits on its event until the owner leaves.
        ///
        /// @param section The RTL_CRITICAL_SECTION's guest address.
        void EnterCriticalSection(bjit::guest::Address section);
        /// RtlLeaveCriticalSection: leaves the critical section once, and where that was its
        /// last recursion and threads wait for it, sets its event for one of them.
        ///
        /// @param section The RTL_CRITICAL_SECTION's guest address.
        void LeaveCriticalSection(bjit::guest::Address section);
        /// RtlAnsiStringToUnicodeString: widens an ANSI_STRING's characters into a
        /// UNICODE_STRING, terminated where the buffer has room.
        ///
        /// NTSTATUS RtlAnsiStringToUnicodeString(PUNICODE_STRING DestinationString, PSTRING
        /// SourceString, BOOLEAN AllocateDestinationString)
        ///
        /// @param destination The UNICODE_STRING's guest address.
        /// @param source The ANSI_STRING's guest address.
        /// @param allocate Whether to allocate the destination's buffer from the pool, rather
        ///        than use the one it has.
        /// @return Success; InvalidParameter where the result would not fit a counted string,
        ///         NoMemory where the pool is exhausted, BufferOverflow where the destination's
        ///         buffer is too small, none of it written.
        std::uint32_t ANSIToUnicode(bjit::guest::Address destination, bjit::guest::Address source, bool allocate);
        /// RtlUnicodeStringToAnsiString: narrows a UNICODE_STRING into an ANSI_STRING,
        /// terminated, each character past 0xFF as '?'.
        ///
        /// NTSTATUS RtlUnicodeStringToAnsiString(PSTRING DestinationString, PUNICODE_STRING
        /// SourceString, BOOLEAN AllocateDestinationString)
        ///
        /// @param destination The ANSI_STRING's guest address.
        /// @param source The UNICODE_STRING's guest address.
        /// @param allocate Whether to allocate the destination's buffer from the pool, rather
        ///        than use the one it has.
        /// @return Success; NoMemory where the pool is exhausted, BufferOverflow where the
        ///         destination's buffer is too small, with as much as fits written and
        ///         terminated, as NT does, or nothing where it has no room at all.
        std::uint32_t UnicodeToANSI(bjit::guest::Address destination, bjit::guest::Address source, bool allocate);

        Dispatcher& dispatcher; ///< Waits on and sets critical sections' events.
        ThreadManager& threads; ///< Finds the calling thread.
        Pool& pool;             ///< Holds the buffers the string conversions allocate.
        const Log& log;         ///< Receives DbgPrint's output.
    };
}
