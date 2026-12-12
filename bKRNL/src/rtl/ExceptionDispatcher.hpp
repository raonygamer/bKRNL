#pragma once

#include "Log.hpp"
#include "exports/ExportTable.hpp"
#include "threads/ThreadManager.hpp"

#include <bjit/guest/Machine.hpp>

namespace bkrnl
{
    // Structured exception handling for the title: RtlRaiseException dispatches an exception
    // to the handlers registered on the thread's FS:[0] chain, and RtlUnwind calls them as it
    // unwinds the chain to a target frame. Handlers run as nested title calls; a handler that
    // resumes elsewhere, as C++ catch blocks and __except blocks do, escapes the call.
    class ExceptionDispatcher
    {
    public:
        ExceptionDispatcher(bjit::guest::Machine& recompiler, ThreadManager& threads, const Log& log) noexcept :
            m_Recompiler(recompiler),
            m_Threads(threads),
            m_Log(log)
        {
        }

        void bind(ExportTable& exports);

    private:
        void raise(bjit::guest::CallFrame& frame);
        void unwind(bjit::guest::CallFrame& frame);
        // Ends the title for an exception no handler took, or one the kernel cannot resume.
        void fail(bjit::guest::CallFrame& frame, bjit::guest::Address record, std::string_view reason);

        bjit::guest::Machine& m_Recompiler;
        ThreadManager& m_Threads;
        const Log& m_Log;
    };
}
