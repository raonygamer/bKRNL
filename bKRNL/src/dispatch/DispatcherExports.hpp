#pragma once

#include "dispatch/DPCQueue.hpp"
#include "dispatch/Dispatcher.hpp"
#include "dispatch/TimerQueue.hpp"
#include "exports/ExportTable.hpp"
#include "memory/Pool.hpp"
#include "objects/ObjectManager.hpp"
#include "threads/ThreadManager.hpp"

namespace bkrnl
{
    // The exports that wait on and signal dispatcher objects, and create them as handles,
    // over the dispatcher, the timer and DPC queues, and the object manager.
    class DispatcherExports
    {
    public:
        DispatcherExports(Dispatcher& dispatcher, TimerQueue& timers, DPCQueue& dpcs, ObjectManager& objects, ThreadManager& threads, Pool& pool) noexcept :
            m_Dispatcher(dispatcher),
            m_Timers(timers),
            m_DPCs(dpcs),
            m_Objects(objects),
            m_Threads(threads),
            m_Pool(pool)
        {
        }

        void bind(ExportTable& exports);

    private:
        // The object a handle refers to, as the dispatcher waits on it: zero for objects
        // that are always signaled, nothing for an invalid handle.
        std::optional<bjit::guest::Address> waitableObject(std::uint32_t handle) const;
        std::uint32_t waitForObject(bjit::guest::CallFrame& frame, bjit::guest::Address object, bool alertable, bjit::guest::Address timeout);
        void waitForHandle(bjit::guest::CallFrame& frame, std::uint32_t handle, bool alertable, bjit::guest::Address timeout);

        // Creates a named or unnamed object with a body from pool, initialized by
        // initialize, and returns its handle in handleOut.
        template <typename Initialize>
        std::uint32_t createObject(ObjectType type, std::uint32_t size, bjit::guest::Address handleOut, bjit::guest::Address attributes, Initialize initialize);

        Dispatcher& m_Dispatcher;
        TimerQueue& m_Timers;
        DPCQueue& m_DPCs;
        ObjectManager& m_Objects;
        ThreadManager& m_Threads;
        Pool& m_Pool;
    };
}
