#pragma once

#include "Log.hpp"
#include "dispatch/Dispatcher.hpp"
#include "exports/ExportTable.hpp"
#include "memory/Pool.hpp"
#include "threads/ThreadManager.hpp"

namespace bkrnl
{
    // The runtime library exports: critical sections, counted strings, memory and time
    // helpers, status conversion and debug output.
    class RtlExports
    {
    public:
        RtlExports(Dispatcher& dispatcher, ThreadManager& threads, Pool& pool, const Log& log) noexcept :
            m_Dispatcher(dispatcher),
            m_Threads(threads),
            m_Pool(pool),
            m_Log(log)
        {
        }

        void bind(ExportTable& exports);

    private:
        void enterCriticalSection(bjit::Address section);
        void leaveCriticalSection(bjit::Address section);
        std::uint32_t ansiToUnicode(bjit::Address destination, bjit::Address source, bool allocate);
        std::uint32_t unicodeToANSI(bjit::Address destination, bjit::Address source, bool allocate);

        Dispatcher& m_Dispatcher;
        ThreadManager& m_Threads;
        Pool& m_Pool;
        const Log& m_Log;
    };
}
