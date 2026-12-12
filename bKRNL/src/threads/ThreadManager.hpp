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
    // Creates, suspends and ends the title's threads, each a bJIT title thread with the Xbox
    // kernel's structures, and keeps them alive while they run. Also runs the kernel's DPC
    // thread, and asks the recompiler to stop once the title's last thread has ended.
    class ThreadManager final : public KernelEntry
    {
    public:
        ThreadManager(bjit::guest::Machine& recompiler, MemoryRegion& system, ObjectManager& objects, Dispatcher& dispatcher, DPCQueue& dpcs, const Log& log) noexcept :
            m_Recompiler(recompiler),
            m_System(system),
            m_Objects(objects),
            m_Dispatcher(dispatcher),
            m_DPCs(dpcs),
            m_Log(log)
        {
        }

        void bindExports(ExportTable& exports);

        // Creates a thread that calls routine with arguments, as stdcall, and ends with its
        // result as exit status. A suspended thread starts when it is first resumed.
        bjit::Result<std::shared_ptr<KernelThread>> create(const ThreadParameters& parameters, bjit::guest::Address routine, std::span<const std::uint32_t> arguments, bool suspended);
        bjit::Result<void> startDPCThread();

        // The calling title thread, or null on other threads. Cached per host thread.
        KernelThread* current();

        // Holds a thread suspended by another at its next kernel entry. Threads at
        // DISPATCH_LEVEL are not suspended, as on the Xbox.
        void enter(bjit::guest::CallFrame& frame) override;

        // KfRaiseIrql and KfLowerIrql for a thread. Holding DISPATCH_LEVEL or above excludes
        // the other threads there, including the DPC thread.
        std::uint8_t raiseIRQL(KernelThread& thread, std::uint8_t irql);
        void lowerIRQL(KernelThread& thread, std::uint8_t irql);

        // guest::Machine callbacks.
        void onThreadStopped(const bjit::guest::StopInfo& stop);
        void onStopRequested();
        // A host thread that calls title code becomes a kernel thread of its own, which does
        // not keep the title running, with the image's TLS: see bjit::guest::ExecutionCallbacks.
        bjit::Result<bjit::guest::ThreadStart> onThreadAttached(bjit::guest::ThreadID id);
        void onThreadDetached(bjit::guest::ThreadID id);

        // The TLS each of the title's threads gets, which the kernel's start sets.
        void setTLSSize(std::uint32_t size) noexcept
        {
            m_TLSSize = size;
        }

        std::uint32_t nextUniqueID() noexcept
        {
            return m_NextUniqueID.fetch_add(4, std::memory_order_relaxed);
        }

    private:
        bjit::Result<void> launchLocked(const std::shared_ptr<KernelThread>& thread, const bjit::guest::ThreadStart& start);
        KernelThread* findLocked(bjit::guest::Address ethread) const;

        void exitCurrent(bjit::guest::CallFrame& frame, std::uint32_t status);
        void runDPCs(bjit::guest::CallFrame& frame);

        void createSystemThread(bjit::guest::CallFrame& frame);
        void suspendThread(bjit::guest::CallFrame& frame);
        void resumeThread(bjit::guest::CallFrame& frame);

        bjit::guest::Machine& m_Recompiler;
        MemoryRegion& m_System;
        ObjectManager& m_Objects;
        Dispatcher& m_Dispatcher;
        DPCQueue& m_DPCs;
        const Log& m_Log;
        DispatchLevelLock m_DispatchLevel;

        mutable std::mutex m_Mutex;
        std::condition_variable m_Resumed;
        std::unordered_map<bjit::guest::ThreadID, std::shared_ptr<KernelThread>> m_Running;
        // Running threads by ETHREAD, for exports that take a thread pointer.
        std::unordered_map<bjit::guest::Address, KernelThread*> m_ByETHREAD;
        // Running threads that are not the kernel's own.
        std::uint32_t m_TitleThreads = 0;
        // Running threads with a suspension pending, so that kernel entry checks nothing
        // when there are none.
        std::atomic<std::uint32_t> m_Suspended = 0;
        std::atomic<std::uint32_t> m_NextUniqueID = 0x10;
        std::uint32_t m_TLSSize = 0;
    };
}
