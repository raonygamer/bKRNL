#include "threads/ThreadManager.hpp"

#include "Status.hpp"
#include "time/Clock.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <thread>
#include <utility>

namespace bkrnl
{
    namespace
    {
        // Threads return here from their start routine. It lies in the flash ROM window, which
        // titles never execute, below bJIT's own addresses there.
        constexpr bjit::Address s_ThreadReturnAddress = 0xFFFFFFE0;
        // The DPC thread's start routine.
        constexpr bjit::Address s_DPCThreadAddress = 0xFFFFFFD0;
        constexpr std::uint32_t s_MinimumStackSize = 0x10000;
        constexpr std::int32_t s_MaximumSuspendCount = 127;
        constexpr std::uint8_t s_DispatchLevel = 2;
        constexpr std::uint32_t s_SuspendCountExceeded = 0xC000004A;

        namespace ordinal
        {
            constexpr std::uint32_t KeDelayExecutionThread = 99;
            constexpr std::uint32_t KeQueryBasePriorityThread = 124;
            constexpr std::uint32_t KeRaiseIrqlToDpcLevel = 129;
            constexpr std::uint32_t KeRestoreFloatingPointState = 139;
            constexpr std::uint32_t KeSaveFloatingPointState = 142;
            constexpr std::uint32_t KeSetBasePriorityThread = 143;
            constexpr std::uint32_t KfRaiseIrql = 160;
            constexpr std::uint32_t KfLowerIrql = 161;
            constexpr std::uint32_t NtResumeThread = 224;
            constexpr std::uint32_t NtSuspendThread = 231;
            constexpr std::uint32_t NtYieldExecution = 238;
            constexpr std::uint32_t PsCreateSystemThreadEx = 255;
            constexpr std::uint32_t PsTerminateSystemThread = 258;
        }

        // The current title thread of the calling host thread. bJIT runs each title thread on
        // its own host thread and never reuses thread IDs, so the entry stays valid while the
        // thread runs.
        struct CurrentThread
        {
            const ThreadManager* Owner;
            bjit::ThreadID ID;
            KernelThread* Thread;
        };

        thread_local CurrentThread s_Current{};
    }

    void ThreadManager::bindExports(ExportTable& exports)
    {
        using bjit::CallFrame;
        using bjit::CallingConvention;

        exports.bindInternal(s_ThreadReturnAddress, CallingConvention::Cdecl, 0, [this](CallFrame& frame)
        {
            exitCurrent(frame, frame.registerValue(bjit::Register::EAX));
        });
        exports.bindInternal(s_DPCThreadAddress, CallingConvention::Stdcall, 0, [this](CallFrame& frame)
        {
            runDPCs(frame);
        });

        // NTSTATUS KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
        exports.bind(ordinal::KeDelayExecutionThread, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            KernelThread* const thread = current();
            const bool alertable = (frame.argument(1) & 0xFF) != 0;
            const auto deadline = clock::deadlineFor(bjit::load<std::int64_t>(frame.argument(2)));
            const std::uint32_t result = m_Dispatcher.delay(thread->Wait, deadline, alertable ? &frame : nullptr);
            frame.returns(result);
        });
        // LONG KeQueryBasePriorityThread(PKTHREAD Thread)
        exports.bind(ordinal::KeQueryBasePriorityThread, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            std::scoped_lock lock(m_Mutex);
            const KernelThread* const thread = findLocked(frame.argument(0));
            frame.returns(static_cast<std::uint32_t>(thread ? thread->BasePriority : 0));
        });
        // LONG KeSetBasePriorityThread(PKTHREAD Thread, LONG Increment)
        exports.bind(ordinal::KeSetBasePriorityThread, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            std::scoped_lock lock(m_Mutex);
            KernelThread* const thread = findLocked(frame.argument(0));
            if (!thread)
            {
                frame.returns(0);
                return;
            }
            frame.returns(static_cast<std::uint32_t>(std::exchange(thread->BasePriority, static_cast<std::int32_t>(frame.argument(1)))));
        });
        // KIRQL KeRaiseIrqlToDpcLevel(void)
        exports.bind(ordinal::KeRaiseIrqlToDpcLevel, CallingConvention::Stdcall, 0, [this](CallFrame& frame)
        {
            frame.returns(raiseIRQL(*current(), s_DispatchLevel));
        });
        // KIRQL FASTCALL KfRaiseIrql(KIRQL NewIrql)
        exports.bind(ordinal::KfRaiseIrql, CallingConvention::Fastcall, 1, [this](CallFrame& frame)
        {
            frame.returns(raiseIRQL(*current(), static_cast<std::uint8_t>(frame.argument(0))));
        });
        // VOID FASTCALL KfLowerIrql(KIRQL NewIrql)
        exports.bind(ordinal::KfLowerIrql, CallingConvention::Fastcall, 1, [this](CallFrame& frame)
        {
            lowerIRQL(*current(), static_cast<std::uint8_t>(frame.argument(0)));
        });
        // The x87 and SSE state belongs to the thread already, so there is nothing to save.
        // NTSTATUS KeSaveFloatingPointState(PKFLOATING_SAVE FloatSave)
        exports.bind(ordinal::KeSaveFloatingPointState, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            frame.returns(status::Success);
        });
        // NTSTATUS KeRestoreFloatingPointState(PKFLOATING_SAVE FloatSave)
        exports.bind(ordinal::KeRestoreFloatingPointState, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            frame.returns(status::Success);
        });
        // NTSTATUS NtSuspendThread(HANDLE ThreadHandle, PULONG PreviousSuspendCount)
        exports.bind(ordinal::NtSuspendThread, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            suspendThread(frame);
        });
        // NTSTATUS NtResumeThread(HANDLE ThreadHandle, PULONG PreviousSuspendCount)
        exports.bind(ordinal::NtResumeThread, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            resumeThread(frame);
        });
        // NTSTATUS NtYieldExecution(void)
        exports.bind(ordinal::NtYieldExecution, CallingConvention::Stdcall, 0, [](CallFrame& frame)
        {
            std::this_thread::yield();
            frame.returns(status::Success);
        });
        exports.bind(ordinal::PsCreateSystemThreadEx, CallingConvention::Stdcall, 10, [this](CallFrame& frame)
        {
            createSystemThread(frame);
        });
        // VOID PsTerminateSystemThread(NTSTATUS ExitStatus)
        exports.bind(ordinal::PsTerminateSystemThread, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            exitCurrent(frame, frame.argument(0));
        });
    }

    // NTSTATUS PsCreateSystemThreadEx(PHANDLE ThreadHandle, SIZE_T ThreadExtensionSize,
    //     SIZE_T KernelStackSize, SIZE_T TlsDataSize, PHANDLE ThreadId, PKSTART_ROUTINE
    //     StartRoutine, PVOID StartContext, BOOLEAN CreateSuspended, BOOLEAN DebuggerThread,
    //     PKSYSTEM_ROUTINE SystemRoutine)
    void ThreadManager::createSystemThread(bjit::CallFrame& frame)
    {
        const bjit::Address handleOut = frame.argument(0);
        const bjit::Address idOut = frame.argument(4);
        const bjit::Address startRoutine = frame.argument(5);
        const std::uint32_t startContext = frame.argument(6);
        const bool suspended = (frame.argument(7) & 0xFF) != 0;
        const bjit::Address systemRoutine = frame.argument(9);

        const ThreadParameters parameters{
            .StackSize = std::max(frame.argument(2), s_MinimumStackSize),
            .TLSSize = frame.argument(3),
            .ExtensionSize = frame.argument(1),
            .UniqueID = nextUniqueID(),
            .System = false,
        };
        // The system routine, XAPI's thread startup, calls the start routine itself.
        const std::array<std::uint32_t, 2> systemArguments = { startRoutine, startContext };
        auto thread = systemRoutine != 0 ? create(parameters, systemRoutine, systemArguments, suspended) : create(parameters, startRoutine, std::span(systemArguments).subspan(1), suspended);
        if (!thread)
        {
            frame.returns(thread.error().Code == bjit::ErrorCode::OutOfMemory ? status::InsufficientResources : status::Unsuccessful);
            return;
        }
        if (handleOut != 0)
        {
            bjit::store(handleOut, m_Objects.insert(*thread));
        }
        if (idOut != 0)
        {
            bjit::store(idOut, (*thread)->uniqueID());
        }
        m_Log.print(LogCategory::Threads, "started thread {} at 0x{:08X}{} · {} KB of stack", (*thread)->uniqueID(), startRoutine, suspended ? ", suspended" : "", parameters.StackSize / 1024);
        frame.returns(status::Success);
    }

    bjit::Result<std::shared_ptr<KernelThread>> ThreadManager::create(const ThreadParameters& parameters, bjit::Address routine, std::span<const std::uint32_t> arguments, bool suspended)
    {
        auto thread = KernelThread::create(m_System, parameters);
        if (!thread)
        {
            return thread;
        }
        const bjit::ThreadStart start = (*thread)->prepareCall(routine, arguments, s_ThreadReturnAddress);
        std::scoped_lock lock(m_Mutex);
        if (suspended)
        {
            (*thread)->SuspendCount = 1;
            (*thread)->PendingStart = start;
            return thread;
        }
        if (auto launched = launchLocked(*thread, start); !launched)
        {
            return std::unexpected(std::move(launched.error()));
        }
        return thread;
    }

    bjit::Result<void> ThreadManager::startDPCThread()
    {
        const ThreadParameters parameters{
            .StackSize = s_MinimumStackSize,
            .TLSSize = 0,
            .ExtensionSize = 0,
            .UniqueID = nextUniqueID(),
            .System = true,
        };
        auto thread = create(parameters, s_DPCThreadAddress, {}, false);
        if (!thread)
        {
            return std::unexpected(std::move(thread.error()));
        }
        return {};
    }

    // Called with the lock held, so that a thread that ends at once finds itself registered.
    bjit::Result<void> ThreadManager::launchLocked(const std::shared_ptr<KernelThread>& thread, const bjit::ThreadStart& start)
    {
        auto id = m_Recompiler.startThread(start);
        if (!id)
        {
            return std::unexpected(std::move(id.error()));
        }
        thread->HostID = *id;
        thread->PendingStart.reset();
        m_Running.emplace(*id, thread);
        m_ByETHREAD.emplace(thread->ethread(), thread.get());
        if (!thread->isSystem())
        {
            m_TitleThreads++;
        }
        return {};
    }

    KernelThread* ThreadManager::findLocked(bjit::Address ethread) const
    {
        const auto it = m_ByETHREAD.find(ethread);
        return it == m_ByETHREAD.end() ? nullptr : it->second;
    }

    KernelThread* ThreadManager::current()
    {
        const bjit::ThreadID id = bjit::Recompiler::currentThread();
        if (s_Current.Owner == this && s_Current.ID == id && s_Current.Thread)
        {
            return s_Current.Thread;
        }
        std::scoped_lock lock(m_Mutex);
        const auto it = m_Running.find(id);
        KernelThread* const thread = it == m_Running.end() ? nullptr : it->second.get();
        s_Current = { this, id, thread };
        return thread;
    }

    void ThreadManager::enter(bjit::CallFrame&)
    {
        if (m_Suspended.load(std::memory_order_acquire) == 0)
        {
            return;
        }
        KernelThread* const thread = current();
        if (!thread || thread->HoldsDispatchLevel)
        {
            return;
        }
        std::unique_lock lock(m_Mutex);
        m_Resumed.wait(lock, [&]
        {
            return thread->SuspendCount == 0 || m_Recompiler.stopRequested();
        });
    }

    void ThreadManager::suspendThread(bjit::CallFrame& frame)
    {
        const auto object = m_Objects.reference(frame.argument(0));
        if (!object || object->type() != ObjectType::Thread)
        {
            frame.returns(status::InvalidHandle);
            return;
        }
        auto& thread = static_cast<KernelThread&>(*object);
        std::int32_t previous = 0;
        {
            std::scoped_lock lock(m_Mutex);
            previous = thread.SuspendCount;
            if (previous == s_MaximumSuspendCount)
            {
                frame.returns(s_SuspendCountExceeded);
                return;
            }
            thread.SuspendCount++;
            if (previous == 0 && thread.HostID)
            {
                m_Suspended.fetch_add(1, std::memory_order_release);
            }
        }
        if (const bjit::Address out = frame.argument(1))
        {
            bjit::store(out, static_cast<std::uint32_t>(previous));
        }
        frame.returns(status::Success);
        // A thread that suspends itself stops here.
        if (&thread == current())
        {
            enter(frame);
        }
    }

    void ThreadManager::resumeThread(bjit::CallFrame& frame)
    {
        const auto object = m_Objects.reference(frame.argument(0));
        if (!object || object->type() != ObjectType::Thread)
        {
            frame.returns(status::InvalidHandle);
            return;
        }
        auto thread = static_cast<KernelThread&>(*object).shared_from_this();
        std::int32_t previous = 0;
        std::uint32_t result = status::Success;
        {
            std::scoped_lock lock(m_Mutex);
            previous = thread->SuspendCount;
            if (previous > 0 && --thread->SuspendCount == 0)
            {
                if (thread->PendingStart)
                {
                    if (auto launched = launchLocked(thread, *thread->PendingStart); !launched)
                    {
                        thread->SuspendCount = previous;
                        result = status::InsufficientResources;
                    }
                }
                else
                {
                    m_Suspended.fetch_sub(1, std::memory_order_release);
                    m_Resumed.notify_all();
                }
            }
        }
        if (const bjit::Address out = frame.argument(1))
        {
            bjit::store(out, static_cast<std::uint32_t>(previous));
        }
        frame.returns(result);
    }

    std::uint8_t ThreadManager::raiseIRQL(KernelThread& thread, std::uint8_t irql)
    {
        const std::uint8_t previous = thread.irql();
        if (previous < s_DispatchLevel && irql >= s_DispatchLevel)
        {
            m_DispatchLevel.acquire();
            thread.HoldsDispatchLevel = true;
        }
        thread.setIRQL(std::max(previous, irql));
        return previous;
    }

    void ThreadManager::lowerIRQL(KernelThread& thread, std::uint8_t irql)
    {
        thread.setIRQL(irql);
        if (thread.HoldsDispatchLevel && irql < s_DispatchLevel)
        {
            thread.HoldsDispatchLevel = false;
            m_DispatchLevel.release();
        }
    }

    // The DPC thread's body: runs each queued DPC at DISPATCH_LEVEL until the kernel stops.
    void ThreadManager::runDPCs(bjit::CallFrame& frame)
    {
        KernelThread& thread = *current();
        while (const auto dpc = m_DPCs.next())
        {
            const std::array<std::uint32_t, 4> arguments = { dpc->DPC, dpc->Context, dpc->Argument1, dpc->Argument2 };
            raiseIRQL(thread, s_DispatchLevel);
            const bjit::TitleCallResult result = frame.call(dpc->Routine, arguments);
            if (result.Status != bjit::TitleCallStatus::Returned)
            {
                // The thread is ending; it releases the dispatch level as it does.
                return;
            }
            lowerIRQL(thread, 0);
        }
        frame.exitThread();
    }

    void ThreadManager::exitCurrent(bjit::CallFrame& frame, std::uint32_t status)
    {
        if (KernelThread* const thread = current())
        {
            thread->setExitStatus(status);
            m_Log.print(LogCategory::Threads, "thread {} ended · status 0x{:08X}", thread->uniqueID(), status);
        }
        frame.exitThread();
    }

    void ThreadManager::onThreadStopped(const bjit::StopInfo& stop)
    {
        std::shared_ptr<KernelThread> ended;
        bool last = false;
        {
            std::scoped_lock lock(m_Mutex);
            const auto it = m_Running.find(stop.Thread);
            if (it == m_Running.end())
            {
                return;
            }
            ended = std::move(it->second);
            m_Running.erase(it);
            m_ByETHREAD.erase(ended->ethread());
            if (ended->SuspendCount > 0)
            {
                m_Suspended.fetch_sub(1, std::memory_order_release);
            }
            last = !ended->isSystem() && --m_TitleThreads == 0;
        }
        if (ended->HoldsDispatchLevel)
        {
            ended->HoldsDispatchLevel = false;
            m_DispatchLevel.release();
        }
        // Threads that wait on the thread object wake as it ends.
        m_Dispatcher.signal(ended->ethread(), 1);
        if (last)
        {
            m_Recompiler.requestStop();
        }
        // Without open handles or references, the thread's memory goes with it here.
    }

    bjit::Result<bjit::ThreadStart> ThreadManager::onThreadAttached(bjit::ThreadID id)
    {
        const ThreadParameters parameters{
            .StackSize = s_MinimumStackSize,
            .TLSSize = m_TLSSize,
            .ExtensionSize = 0,
            .UniqueID = nextUniqueID(),
            .System = true,
        };
        auto thread = KernelThread::create(m_System, parameters);
        if (!thread)
        {
            return std::unexpected(std::move(thread.error()));
        }
        // XAPI's thread startup fills a thread's TLS from the image's template; an attached
        // thread runs none, so the kernel does.
        const bjit::XBEImage* const image = m_Recompiler.image();
        if (const auto* tls = image && image->tlsDirectory() ? &*image->tlsDirectory() : nullptr; tls && std::uint64_t(tls->DataEnd) - tls->DataStart + tls->ZeroFillSize <= m_TLSSize)
        {
            const std::uint32_t data = tls->DataEnd - tls->DataStart;
            std::memcpy(bjit::toPointer<void>((*thread)->tlsData()), bjit::toPointer<const void>(tls->DataStart), data);
            std::memset(bjit::toPointer<void>((*thread)->tlsData() + data), 0, tls->ZeroFillSize);
            bjit::TitleWrites::note((*thread)->tlsData(), data + tls->ZeroFillSize);
        }
        const bjit::ThreadStart start = (*thread)->prepareCall(0, {}, s_ThreadReturnAddress);
        std::scoped_lock lock(m_Mutex);
        (*thread)->HostID = id;
        m_Running.emplace(id, *thread);
        m_ByETHREAD.emplace((*thread)->ethread(), thread->get());
        m_Log.print(LogCategory::Threads, "attached thread {} for a host thread", (*thread)->uniqueID());
        return start;
    }

    void ThreadManager::onThreadDetached(bjit::ThreadID id)
    {
        std::shared_ptr<KernelThread> detached;
        {
            std::scoped_lock lock(m_Mutex);
            const auto it = m_Running.find(id);
            if (it == m_Running.end())
            {
                return;
            }
            detached = std::move(it->second);
            m_Running.erase(it);
            m_ByETHREAD.erase(detached->ethread());
        }
        if (detached->HoldsDispatchLevel)
        {
            detached->HoldsDispatchLevel = false;
            m_DispatchLevel.release();
        }
        m_Dispatcher.signal(detached->ethread(), 1);
    }

    void ThreadManager::onStopRequested()
    {
        std::scoped_lock lock(m_Mutex);
        m_Resumed.notify_all();
    }
}
