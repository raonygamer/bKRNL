#pragma once

#include "Log.hpp"
#include "exports/ExportTable.hpp"
#include "threads/ThreadManager.hpp"

#include <bjit/guest/Machine.hpp>

namespace bkrnl
{
    /// Structured exception handling for the title: RtlRaiseException dispatches an exception
    /// to the handlers registered on the thread's FS:[0] chain, and RtlUnwind calls them as it
    /// unwinds the chain to a target frame.
    ///
    /// Handlers run as nested title calls; a handler that resumes elsewhere, as C++ catch
    /// blocks and __except blocks do, escapes the call.
    class ExceptionDispatcher
    {
    public:
        /// Makes the exports over the kernel's parts, which must outlive it.
        ///
        /// @param guestMachine The machine, which an unhandled exception stops.
        /// @param threadManager Finds the calling thread, whose KPCR holds its handler chain.
        /// @param logSink Receives the exceptions that end the title, as
        ///        LogCategory::Diagnostics.
        ExceptionDispatcher(bjit::guest::Machine& guestMachine, ThreadManager& threadManager, const Log& logSink) noexcept :
            machine(guestMachine),
            threads(threadManager),
            log(logSink)
        {
        }

        /// Binds RtlRaiseException and RtlUnwind.
        ///
        /// @param exports The table to bind them in.
        void Bind(ExportTable& exports);

    private:
        /// RtlRaiseException: calls the thread's handlers in turn, from FS:[0] on, with the
        /// record and the caller's context, until one continues execution.
        ///
        /// VOID RtlRaiseException(PEXCEPTION_RECORD ExceptionRecord)
        ///
        /// A handler that continues returns to the caller with the registers it left in the
        /// context; a nested exception continues past the frame the nested dispatch reached.
        /// The title ends where no handler takes the exception, where one continues a
        /// noncontinuable exception, or where it resumes anywhere but the caller.
        ///
        /// @param frame The export's call, its argument the EXCEPTION_RECORD.
        void Raise(bjit::guest::CallFrame& frame);
        /// RtlUnwind: calls the thread's handlers from FS:[0] to the target frame, unwinding,
        /// and takes each off the chain, then returns ReturnValue.
        ///
        /// VOID RtlUnwind(PVOID TargetFrame, PVOID TargetIp, PEXCEPTION_RECORD ExceptionRecord,
        /// PVOID ReturnValue)
        ///
        /// Without a record, it makes one for STATUS_UNWIND; without a target frame, it
        /// unwinds the whole chain as an exit unwind. A collided unwind continues from where
        /// the other unwind got to; any disposition but that and continue search ends the
        /// title.
        ///
        /// @param frame The export's call.
        void Unwind(bjit::guest::CallFrame& frame);
        /// Ends the title for an exception no handler took, or one the kernel cannot resume:
        /// logs it, requests a stop and ends the calling thread.
        ///
        /// @param frame The export's call, on the thread to end.
        /// @param record The EXCEPTION_RECORD's guest address.
        /// @param reason Why, for the log.
        void Fail(bjit::guest::CallFrame& frame, bjit::guest::Address record, std::string_view reason);

        bjit::guest::Machine& machine; ///< The machine, which an unhandled exception stops.
        ThreadManager& threads;        ///< Finds the calling thread.
        const Log& log;                ///< Receives the exceptions that end the title.
    };
}
