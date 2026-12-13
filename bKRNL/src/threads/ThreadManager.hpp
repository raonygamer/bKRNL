#pragma once

#include "Log.hpp"
#include "dispatch/DPCQueue.hpp"
#include "dispatch/Dispatcher.hpp"
#include "exports/ExportTable.hpp"
#include "memory/MemoryRegion.hpp"
#include "objects/ObjectManager.hpp"
#include "threads/DispatchLevelLock.hpp"
#include "threads/KernelThread.hpp"

#include <bjit/guest/Machine.hpp>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>

namespace bkrnl
{
    /// Creates, suspends and ends the title's threads, each a bJIT title thread with the Xbox
    /// kernel's structures, and keeps them alive while they run.
    ///
    /// Also runs the kernel's DPC thread, and asks the machine to stop once the title's last
    /// thread has ended.
    class ThreadManager final : public KernelEntry
    {
    public:
        /// Makes a manager with no threads, over the kernel's parts, which must outlive it.
        ///
        /// @param guestMachine Runs the threads.
        /// @param systemMemory Where threads' control areas and stacks go.
        /// @param objectManager Hands out thread handles and resolves them.
        /// @param kernelDispatcher Signals a thread's object as it ends, and runs its waits.
        /// @param dpcQueue The DPCs the DPC thread runs.
        /// @param logSink Where thread starts and ends are logged.
        ThreadManager(bjit::guest::Machine& guestMachine, MemoryRegion& systemMemory, ObjectManager& objectManager, Dispatcher& kernelDispatcher, DPCQueue& dpcQueue, const Log& logSink) noexcept :
            machine(guestMachine),
            system(systemMemory),
            objects(objectManager),
            dispatcher(kernelDispatcher),
            dpcs(dpcQueue),
            log(logSink)
        {
        }

        /// Binds the thread, IRQL and delay exports, and the internal addresses threads return
        /// to and the DPC thread starts at.
        ///
        /// @param exports The table to bind them in.
        /// @note ThreadReturnAddress (0xFFFFFFE0) and DPCThreadAddress (0xFFFFFFD0) lie in the
        ///       flash ROM window, which titles never execute, below bJIT's own addresses there.
        void BindExports(ExportTable& exports);

        /// Creates a thread that calls a routine, as stdcall, and ends with its result as exit
        /// status.
        ///
        /// @param parameters Its stack, TLS, extension, ID and whether it is the kernel's own.
        /// @param routine The guest routine it starts in.
        /// @param arguments The routine's arguments, first first.
        /// @param startSuspended Whether it waits to be resumed before it starts.
        /// @return The thread, OutOfMemory where system memory is exhausted, or the machine's
        ///         error where no host thread can be started.
        bjit::Result<std::shared_ptr<KernelThread>> Create(const ThreadParameters& parameters, bjit::guest::Address routine, std::span<const std::uint32_t> arguments, bool startSuspended);

        /// Starts the kernel's DPC thread, which runs queued DPCs at DISPATCH_LEVEL until the
        /// DPC queue stops.
        ///
        /// @return Nothing, or why the thread could not be created.
        bjit::Result<void> StartDPCThread();

        /// Finds the calling title thread, cached per host thread.
        ///
        /// @return The thread, or null on host threads that run none.
        KernelThread* GetCurrent();

        /// Holds a thread suspended by another at its next kernel entry, until it is resumed
        /// or the title stops.
        ///
        /// Threads at DISPATCH_LEVEL are not suspended, as on the Xbox. Costs one atomic load
        /// while no thread is suspended.
        ///
        /// @param frame The export's frame; unused.
        void Enter(bjit::guest::CallFrame& frame) override;

        /// Raises a thread's IRQL, as KfRaiseIrql does; raising it to DISPATCH_LEVEL or above
        /// waits for and takes the dispatch level lock, excluding the other threads there,
        /// including the DPC thread.
        ///
        /// @param thread The thread, which must be the calling one.
        /// @param irql The IRQL wanted; one below the current one leaves it unchanged.
        /// @return The previous IRQL.
        std::uint8_t RaiseIRQL(KernelThread& thread, std::uint8_t irql);

        /// Lowers a thread's IRQL, as KfLowerIrql does, releasing the dispatch level lock
        /// where it falls below DISPATCH_LEVEL.
        ///
        /// @param thread The thread, which must be the calling one.
        /// @param irql The new IRQL.
        void LowerIRQL(KernelThread& thread, std::uint8_t irql);

        /// The guest::Machine callback for a thread that stopped: forgets it, releases the
        /// dispatch level it held, signals its thread object, and requests the machine's stop
        /// once the title's last thread has ended.
        ///
        /// @param stop Which thread stopped, and how.
        void OnThreadStopped(const bjit::guest::StopInfo& stop);

        /// The guest::Machine callback for a stop request: wakes suspended threads, so that
        /// they see it.
        void OnStopRequested();

        /// Makes a host thread that calls title code a kernel thread of its own, which does
        /// not keep the title running, with the image's TLS: see bjit::guest::ExecutionCallbacks.
        ///
        /// @param id The bJIT thread ID of the attached host thread.
        /// @return Where the thread starts: its stack and its FS base, the KPCR; or OutOfMemory
        ///         where system memory is exhausted.
        bjit::Result<bjit::guest::ThreadStart> OnThreadAttached(bjit::guest::ThreadID id);

        /// Forgets an attached host thread, releasing the dispatch level it held and
        /// signalling its thread object.
        ///
        /// @param id The bJIT thread ID of the detached host thread.
        void OnThreadDetached(bjit::guest::ThreadID id);

        /// Sets the TLS each of the title's attached threads gets, which the kernel's start
        /// sets from the image.
        ///
        /// @param size The bytes of TLS.
        void SetTLSSize(std::uint32_t size) noexcept
        {
            tlsSize = size;
        }

        /// Hands out a thread ID: multiples of 4 from 0x10, as handles are.
        ///
        /// @return The ID, unique for the kernel's lifetime.
        std::uint32_t NextUniqueID() noexcept
        {
            return nextUniqueID.fetch_add(4, std::memory_order_relaxed);
        }

    private:
        /// Starts a created thread on the machine and registers it as running.
        ///
        /// @param thread The thread.
        /// @param start Where it starts.
        /// @return Nothing, or the machine's error where no host thread can be started.
        /// @note Call with the lock held, so that a thread that ends at once finds itself
        ///       registered.
        bjit::Result<void> LaunchLocked(const std::shared_ptr<KernelThread>& thread, const bjit::guest::ThreadStart& start);

        /// Finds a running thread by its ETHREAD, with the lock held.
        ///
        /// @param ethread The ETHREAD's guest address, as exports that take a thread pointer
        ///        receive it.
        /// @return The thread, or null where none runs there.
        KernelThread* FindLocked(bjit::guest::Address ethread) const;

        /// Ends the calling thread with an exit status, as PsTerminateSystemThread and a
        /// return from the start routine do.
        ///
        /// @param frame The calling export's frame.
        /// @param status The exit status, stored in the ETHREAD.
        void ExitCurrent(bjit::guest::CallFrame& frame, std::uint32_t status);

        /// The DPC thread's body: runs each queued DPC at DISPATCH_LEVEL until the DPC queue
        /// stops, then ends the thread.
        ///
        /// @param frame The thread's frame, on which the DPC routines are called.
        void RunDPCs(bjit::guest::CallFrame& frame);

        /// PsCreateSystemThreadEx(PHANDLE ThreadHandle, SIZE_T ThreadExtensionSize,
        /// SIZE_T KernelStackSize, SIZE_T TlsDataSize, PHANDLE ThreadId, PKSTART_ROUTINE
        /// StartRoutine, PVOID StartContext, BOOLEAN CreateSuspended, BOOLEAN DebuggerThread,
        /// PKSYSTEM_ROUTINE SystemRoutine).
        ///
        /// Where the title passes a system routine, XAPI's thread startup, the thread starts
        /// there with the start routine and context as arguments; otherwise it starts in the
        /// start routine with the context. Stacks are at least MinimumStackSize.
        ///
        /// @param frame The export's frame, whose result it sets: STATUS_SUCCESS,
        ///        STATUS_INSUFFICIENT_RESOURCES where memory is exhausted, or
        ///        STATUS_UNSUCCESSFUL.
        void CreateSystemThread(bjit::guest::CallFrame& frame);

        /// NtSuspendThread(HANDLE ThreadHandle, PULONG PreviousSuspendCount). The thread stops
        /// at its next kernel entry; a thread that suspends itself stops at once.
        ///
        /// @param frame The export's frame, whose result it sets: STATUS_SUCCESS,
        ///        STATUS_INVALID_HANDLE for a handle that names no thread, or
        ///        STATUS_SUSPEND_COUNT_EXCEEDED at MaximumSuspendCount.
        void SuspendThread(bjit::guest::CallFrame& frame);

        /// NtResumeThread(HANDLE ThreadHandle, PULONG PreviousSuspendCount). A thread created
        /// suspended starts when its count reaches zero.
        ///
        /// @param frame The export's frame, whose result it sets: STATUS_SUCCESS,
        ///        STATUS_INVALID_HANDLE for a handle that names no thread, or
        ///        STATUS_INSUFFICIENT_RESOURCES where a pending thread cannot be started.
        void ResumeThread(bjit::guest::CallFrame& frame);

        bjit::guest::Machine& machine;   ///< Runs the threads.
        MemoryRegion& system;            ///< Where threads' control areas and stacks go.
        ObjectManager& objects;          ///< Hands out and resolves thread handles.
        Dispatcher& dispatcher;          ///< Signals thread objects and runs delays.
        DPCQueue& dpcs;                  ///< The DPCs the DPC thread runs.
        const Log& log;                  ///< Where thread starts and ends are logged.
        DispatchLevelLock dispatchLevel; ///< Held by the thread at DISPATCH_LEVEL or above.

        mutable std::mutex mutex;                                                         ///< Guards the thread table and each KernelThread's suspension state.
        std::condition_variable resumed;                                                  ///< Notified when a thread is resumed or the title stops.
        std::unordered_map<bjit::guest::ThreadID, std::shared_ptr<KernelThread>> running; ///< Running threads by bJIT thread ID; this keeps them alive.
        std::unordered_map<bjit::guest::Address, KernelThread*> byETHREAD;                ///< Running threads by ETHREAD, for exports that take a thread pointer.
        std::uint32_t titleThreads = 0;                                                   ///< Running threads that are not the kernel's own.
        std::atomic<std::uint32_t> suspended = 0;                                         ///< Running threads with a suspension pending, so that kernel entry checks nothing when there are none.
        std::atomic<std::uint32_t> nextUniqueID = 0x10;                                   ///< The next thread ID NextUniqueID hands out.
        std::uint32_t tlsSize = 0;                                                        ///< The TLS each attached thread gets.
    };
}
