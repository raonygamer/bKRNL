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
    /// The exports that wait on and signal dispatcher objects, and create them as handles,
    /// over the dispatcher, the timer and DPC queues, and the object manager.
    class DispatcherExports
    {
    public:
        /// Makes the exports over the kernel's parts, which must outlive it.
        ///
        /// @param kernelDispatcher Waits on and signals the objects.
        /// @param timerQueue Sets and cancels timers.
        /// @param dpcQueue Queues and dequeues DPCs.
        /// @param objectManager Resolves handles and names.
        /// @param threadManager Finds the calling thread, for its wait state.
        /// @param kernelPool Holds the bodies of the objects NtCreate* make.
        DispatcherExports(Dispatcher& kernelDispatcher, TimerQueue& timerQueue, DPCQueue& dpcQueue, ObjectManager& objectManager, ThreadManager& threadManager, Pool& kernelPool) noexcept :
            dispatcher(kernelDispatcher),
            timers(timerQueue),
            dpcs(dpcQueue),
            objects(objectManager),
            threads(threadManager),
            pool(kernelPool)
        {
        }

        /// Binds the wait, event, semaphore, timer and DPC exports.
        ///
        /// @param exports The table to bind them in.
        void Bind(ExportTable& exports);

    private:
        /// Finds the object a handle refers to, as the dispatcher waits on it.
        ///
        /// @param handle The title's handle.
        /// @return The dispatcher object's guest address, zero for objects that are always
        ///         signaled, or nothing for an invalid handle.
        std::optional<bjit::guest::Address> WaitableObject(std::uint32_t handle) const;

        /// Waits on one object for the calling thread.
        ///
        /// @param frame The export's call frame, on which an alertable wait runs APCs.
        /// @param object The dispatcher object's guest address; zero returns at once.
        /// @param alertable Whether queued user APCs end the wait.
        /// @param timeout The guest address of an NT timeout, or 0 to wait without a limit.
        /// @return The wait's NTSTATUS, as Dispatcher::Wait returns it, or STATUS_SUCCESS
        ///         for @p object zero.
        std::uint32_t WaitForObject(bjit::guest::CallFrame& frame, bjit::guest::Address object, bool alertable, bjit::guest::Address timeout);

        /// Waits on the object a handle refers to, and sets the export's result.
        ///
        /// @param frame The export's call frame, whose result it sets: the wait's NTSTATUS,
        ///        or STATUS_INVALID_HANDLE.
        /// @param handle The title's handle.
        /// @param alertable Whether queued user APCs end the wait.
        /// @param timeout The guest address of an NT timeout, or 0 to wait without a limit.
        void WaitForHandle(bjit::guest::CallFrame& frame, std::uint32_t handle, bool alertable, bjit::guest::Address timeout);

        /// Creates a named or unnamed object with a body from pool, or opens the object that
        /// already has the name.
        ///
        /// @tparam Initialize Callable with the body's guest address.
        /// @param type The object's type.
        /// @param size The body's size in bytes.
        /// @param handleOut Where to store the handle.
        /// @param attributes The guest's OBJECT_ATTRIBUTES, which may name the object, or 0.
        /// @param initialize Fills in a new body; not called when the name exists.
        /// @return STATUS_SUCCESS; STATUS_OBJECT_NAME_EXISTS when it opened an existing object;
        ///         STATUS_OBJECT_TYPE_MISMATCH where that object has another type; or
        ///         STATUS_INSUFFICIENT_RESOURCES where the pool is exhausted.
        template <typename Initialize>
        std::uint32_t CreateObject(ObjectType type, std::uint32_t size, bjit::guest::Address handleOut, bjit::guest::Address attributes, Initialize initialize);

        Dispatcher& dispatcher; ///< Waits on and signals the objects.
        TimerQueue& timers;     ///< Sets and cancels timers.
        DPCQueue& dpcs;         ///< Queues and dequeues DPCs.
        ObjectManager& objects; ///< Resolves handles and names.
        ThreadManager& threads; ///< Finds the calling thread.
        Pool& pool;             ///< Holds the bodies of created objects.
    };
}
