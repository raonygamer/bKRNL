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
        /// Where threads return from their start routine, which ends them with the routine's
        /// result.
        ///
        /// @note It lies in the flash ROM window, which titles never execute, below bJIT's own
        ///       addresses there.
        constexpr bjit::guest::Address ThreadReturnAddress = 0xFFFFFFE0;
        /// The DPC thread's start routine, in the flash ROM window like ThreadReturnAddress.
        constexpr bjit::guest::Address DPCThreadAddress = 0xFFFFFFD0;
        /// The smallest stack a thread gets, whatever the title asks for.
        constexpr std::uint32_t MinimumStackSize = 0x10000;
        /// The most times a thread may be suspended at once, MAXIMUM_SUSPEND_COUNT.
        constexpr std::int32_t MaximumSuspendCount = 127;
        /// DISPATCH_LEVEL, the IRQL at and above which threads exclude each other.
        constexpr std::uint8_t DispatchLevel = 2;
        /// STATUS_SUSPEND_COUNT_EXCEEDED.
        constexpr std::uint32_t SuspendCountExceeded = 0xC000004A;

        /// The export ordinals of the functions bound here, by the kernel's names for them.
        namespace ordinal
        {
            constexpr std::uint32_t KeDelayExecutionThread = 99;       ///< KeDelayExecutionThread's export ordinal.
            constexpr std::uint32_t KeQueryBasePriorityThread = 124;   ///< KeQueryBasePriorityThread's export ordinal.
            constexpr std::uint32_t KeRaiseIrqlToDpcLevel = 129;       ///< KeRaiseIrqlToDpcLevel's export ordinal.
            constexpr std::uint32_t KeRestoreFloatingPointState = 139; ///< KeRestoreFloatingPointState's export ordinal.
            constexpr std::uint32_t KeSaveFloatingPointState = 142;    ///< KeSaveFloatingPointState's export ordinal.
            constexpr std::uint32_t KeSetBasePriorityThread = 143;     ///< KeSetBasePriorityThread's export ordinal.
            constexpr std::uint32_t KfRaiseIrql = 160;                 ///< KfRaiseIrql's export ordinal.
            constexpr std::uint32_t KfLowerIrql = 161;                 ///< KfLowerIrql's export ordinal.
            constexpr std::uint32_t NtResumeThread = 224;              ///< NtResumeThread's export ordinal.
            constexpr std::uint32_t NtSuspendThread = 231;             ///< NtSuspendThread's export ordinal.
            constexpr std::uint32_t NtYieldExecution = 238;            ///< NtYieldExecution's export ordinal.
            constexpr std::uint32_t PsCreateSystemThreadEx = 255;      ///< PsCreateSystemThreadEx's export ordinal.
            constexpr std::uint32_t PsTerminateSystemThread = 258;     ///< PsTerminateSystemThread's export ordinal.
        }

        /// The current title thread of the calling host thread, as ThreadManager::GetCurrent
        /// caches it.
        ///
        /// @note bJIT runs each title thread on its own host thread and never reuses thread
        ///       IDs, so the entry stays valid while the thread runs.
        struct CurrentThread
        {
            const ThreadManager* Owner; ///< The manager that found it, so that another kernel's manager in the process does not use it.
            bjit::guest::ThreadID ID;   ///< The host thread's bJIT thread ID.
            KernelThread* Thread;       ///< The title thread, or null where it had none.
        };

        /// The calling host thread's cached current thread.
        thread_local CurrentThread Current{};
    }

    void ThreadManager::BindExports(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        exports.BindInternal(ThreadReturnAddress, CallingConvention::Cdecl, 0, [this](CallFrame& frame)
        {
            ExitCurrent(frame, frame.GetRegister(bjit::guest::Register::EAX));
        });
        exports.BindInternal(DPCThreadAddress, CallingConvention::Stdcall, 0, [this](CallFrame& frame)
        {
            RunDPCs(frame);
        });

        // NTSTATUS KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
        exports.Bind(ordinal::KeDelayExecutionThread, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            KernelThread* const thread = GetCurrent();
            const bool alertable = (frame.GetArgument(1) & 0xFF) != 0;
            const auto deadline = clock::DeadlineFor(bjit::guest::Load<std::int64_t>(frame.GetArgument(2)));
            const std::uint32_t result = dispatcher.Delay(thread->Wait, deadline, alertable ? &frame : nullptr);
            frame.SetResult(result);
        });
        // LONG KeQueryBasePriorityThread(PKTHREAD Thread)
        exports.Bind(ordinal::KeQueryBasePriorityThread, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            std::scoped_lock lock(mutex);
            const KernelThread* const thread = FindLocked(frame.GetArgument(0));
            frame.SetResult(static_cast<std::uint32_t>(thread ? thread->BasePriority : 0));
        });
        // LONG KeSetBasePriorityThread(PKTHREAD Thread, LONG Increment)
        exports.Bind(ordinal::KeSetBasePriorityThread, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            std::scoped_lock lock(mutex);
            KernelThread* const thread = FindLocked(frame.GetArgument(0));
            if (!thread)
            {
                frame.SetResult(0);
                return;
            }
            frame.SetResult(static_cast<std::uint32_t>(std::exchange(thread->BasePriority, static_cast<std::int32_t>(frame.GetArgument(1)))));
        });
        // KIRQL KeRaiseIrqlToDpcLevel(void)
        exports.Bind(ordinal::KeRaiseIrqlToDpcLevel, CallingConvention::Stdcall, 0, [this](CallFrame& frame)
        {
            frame.SetResult(RaiseIRQL(*GetCurrent(), DispatchLevel));
        });
        // KIRQL FASTCALL KfRaiseIrql(KIRQL NewIrql)
        exports.Bind(ordinal::KfRaiseIrql, CallingConvention::Fastcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(RaiseIRQL(*GetCurrent(), static_cast<std::uint8_t>(frame.GetArgument(0))));
        });
        // VOID FASTCALL KfLowerIrql(KIRQL NewIrql)
        exports.Bind(ordinal::KfLowerIrql, CallingConvention::Fastcall, 1, [this](CallFrame& frame)
        {
            LowerIRQL(*GetCurrent(), static_cast<std::uint8_t>(frame.GetArgument(0)));
        });
        // The x87 and SSE state belongs to the thread already, so there is nothing to save.
        // NTSTATUS KeSaveFloatingPointState(PKFLOATING_SAVE FloatSave)
        exports.Bind(ordinal::KeSaveFloatingPointState, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            frame.SetResult(status::Success);
        });
        // NTSTATUS KeRestoreFloatingPointState(PKFLOATING_SAVE FloatSave)
        exports.Bind(ordinal::KeRestoreFloatingPointState, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            frame.SetResult(status::Success);
        });
        // NTSTATUS NtSuspendThread(HANDLE ThreadHandle, PULONG PreviousSuspendCount)
        exports.Bind(ordinal::NtSuspendThread, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            SuspendThread(frame);
        });
        // NTSTATUS NtResumeThread(HANDLE ThreadHandle, PULONG PreviousSuspendCount)
        exports.Bind(ordinal::NtResumeThread, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            ResumeThread(frame);
        });
        // NTSTATUS NtYieldExecution(void)
        exports.Bind(ordinal::NtYieldExecution, CallingConvention::Stdcall, 0, [](CallFrame& frame)
        {
            std::this_thread::yield();
            frame.SetResult(status::Success);
        });
        exports.Bind(ordinal::PsCreateSystemThreadEx, CallingConvention::Stdcall, 10, [this](CallFrame& frame)
        {
            CreateSystemThread(frame);
        });
        // VOID PsTerminateSystemThread(NTSTATUS ExitStatus)
        exports.Bind(ordinal::PsTerminateSystemThread, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            ExitCurrent(frame, frame.GetArgument(0));
        });
    }

    void ThreadManager::CreateSystemThread(bjit::guest::CallFrame& frame)
    {
        const bjit::guest::Address handleOut = frame.GetArgument(0);
        const bjit::guest::Address idOut = frame.GetArgument(4);
        const bjit::guest::Address startRoutine = frame.GetArgument(5);
        const std::uint32_t startContext = frame.GetArgument(6);
        const bool createSuspended = (frame.GetArgument(7) & 0xFF) != 0;
        const bjit::guest::Address systemRoutine = frame.GetArgument(9);

        const ThreadParameters parameters{
            .StackSize = std::max(frame.GetArgument(2), MinimumStackSize),
            .TLSSize = frame.GetArgument(3),
            .ExtensionSize = frame.GetArgument(1),
            .UniqueID = NextUniqueID(),
            .System = false,
        };
        // The system routine, XAPI's thread startup, calls the start routine itself.
        const std::array<std::uint32_t, 2> systemArguments = { startRoutine, startContext };
        auto thread = systemRoutine != 0 ? Create(parameters, systemRoutine, systemArguments, createSuspended) : Create(parameters, startRoutine, std::span(systemArguments).subspan(1), createSuspended);
        if (!thread)
        {
            frame.SetResult(thread.error().Code == bjit::ErrorCode::OutOfMemory ? status::InsufficientResources : status::Unsuccessful);
            return;
        }
        if (handleOut != 0)
        {
            bjit::guest::Store(handleOut, objects.Insert(*thread));
        }
        if (idOut != 0)
        {
            bjit::guest::Store(idOut, (*thread)->GetUniqueID());
        }
        log.Print(LogCategory::Threads, "started {} at 0x{:08X}{}, stack {} KB", (*thread)->GetUniqueID(), startRoutine, createSuspended ? ", suspended" : "", parameters.StackSize / 1024);
        frame.SetResult(status::Success);
    }

    bjit::Result<std::shared_ptr<KernelThread>> ThreadManager::Create(const ThreadParameters& parameters, bjit::guest::Address routine, std::span<const std::uint32_t> arguments, bool startSuspended)
    {
        auto thread = KernelThread::Create(system, parameters);
        if (!thread)
        {
            return thread;
        }
        const bjit::guest::ThreadStart start = (*thread)->PrepareCall(routine, arguments, ThreadReturnAddress);
        std::scoped_lock lock(mutex);
        if (startSuspended)
        {
            (*thread)->SuspendCount = 1;
            (*thread)->PendingStart = start;
            return thread;
        }
        if (auto launched = LaunchLocked(*thread, start); !launched)
        {
            return std::unexpected(std::move(launched.error()));
        }
        return thread;
    }

    bjit::Result<void> ThreadManager::StartDPCThread()
    {
        const ThreadParameters parameters{
            .StackSize = MinimumStackSize,
            .TLSSize = 0,
            .ExtensionSize = 0,
            .UniqueID = NextUniqueID(),
            .System = true,
        };
        auto thread = Create(parameters, DPCThreadAddress, {}, false);
        if (!thread)
        {
            return std::unexpected(std::move(thread.error()));
        }
        return {};
    }

    bjit::Result<void> ThreadManager::LaunchLocked(const std::shared_ptr<KernelThread>& thread, const bjit::guest::ThreadStart& start)
    {
        auto id = machine.StartThread(start);
        if (!id)
        {
            return std::unexpected(std::move(id.error()));
        }
        thread->HostID = *id;
        thread->PendingStart.reset();
        running.emplace(*id, thread);
        byETHREAD.emplace(thread->GetETHREAD(), thread.get());
        if (!thread->IsSystem())
        {
            titleThreads++;
        }
        return {};
    }

    KernelThread* ThreadManager::FindLocked(bjit::guest::Address ethread) const
    {
        const auto it = byETHREAD.find(ethread);
        return it == byETHREAD.end() ? nullptr : it->second;
    }

    KernelThread* ThreadManager::GetCurrent()
    {
        const bjit::guest::ThreadID id = bjit::guest::Machine::GetCurrentThread();
        if (Current.Owner == this && Current.ID == id && Current.Thread)
        {
            return Current.Thread;
        }
        std::scoped_lock lock(mutex);
        const auto it = running.find(id);
        KernelThread* const thread = it == running.end() ? nullptr : it->second.get();
        Current = { this, id, thread };
        return thread;
    }

    void ThreadManager::Enter(bjit::guest::CallFrame&)
    {
        if (suspended.load(std::memory_order_acquire) == 0)
        {
            return;
        }
        KernelThread* const thread = GetCurrent();
        if (!thread || thread->HoldsDispatchLevel)
        {
            return;
        }
        std::unique_lock lock(mutex);
        resumed.wait(lock, [&]
        {
            return thread->SuspendCount == 0 || machine.IsStopRequested();
        });
    }

    void ThreadManager::SuspendThread(bjit::guest::CallFrame& frame)
    {
        const auto object = objects.Reference(frame.GetArgument(0));
        if (!object || object->GetType() != ObjectType::Thread)
        {
            frame.SetResult(status::InvalidHandle);
            return;
        }
        auto& thread = static_cast<KernelThread&>(*object);
        std::int32_t previous = 0;
        {
            std::scoped_lock lock(mutex);
            previous = thread.SuspendCount;
            if (previous == MaximumSuspendCount)
            {
                frame.SetResult(SuspendCountExceeded);
                return;
            }
            thread.SuspendCount++;
            if (previous == 0 && thread.HostID)
            {
                suspended.fetch_add(1, std::memory_order_release);
            }
        }
        if (const bjit::guest::Address out = frame.GetArgument(1))
        {
            bjit::guest::Store(out, static_cast<std::uint32_t>(previous));
        }
        frame.SetResult(status::Success);
        // A thread that suspends itself stops here.
        if (&thread == GetCurrent())
        {
            Enter(frame);
        }
    }

    void ThreadManager::ResumeThread(bjit::guest::CallFrame& frame)
    {
        const auto object = objects.Reference(frame.GetArgument(0));
        if (!object || object->GetType() != ObjectType::Thread)
        {
            frame.SetResult(status::InvalidHandle);
            return;
        }
        auto thread = static_cast<KernelThread&>(*object).shared_from_this();
        std::int32_t previous = 0;
        std::uint32_t result = status::Success;
        {
            std::scoped_lock lock(mutex);
            previous = thread->SuspendCount;
            if (previous > 0 && --thread->SuspendCount == 0)
            {
                if (thread->PendingStart)
                {
                    if (auto launched = LaunchLocked(thread, *thread->PendingStart); !launched)
                    {
                        thread->SuspendCount = previous;
                        result = status::InsufficientResources;
                    }
                }
                else
                {
                    suspended.fetch_sub(1, std::memory_order_release);
                    resumed.notify_all();
                }
            }
        }
        if (const bjit::guest::Address out = frame.GetArgument(1))
        {
            bjit::guest::Store(out, static_cast<std::uint32_t>(previous));
        }
        frame.SetResult(result);
    }

    std::uint8_t ThreadManager::RaiseIRQL(KernelThread& thread, std::uint8_t irql)
    {
        const std::uint8_t previous = thread.GetIRQL();
        if (previous < DispatchLevel && irql >= DispatchLevel)
        {
            dispatchLevel.Acquire();
            thread.HoldsDispatchLevel = true;
        }
        thread.SetIRQL(std::max(previous, irql));
        return previous;
    }

    void ThreadManager::LowerIRQL(KernelThread& thread, std::uint8_t irql)
    {
        thread.SetIRQL(irql);
        if (thread.HoldsDispatchLevel && irql < DispatchLevel)
        {
            thread.HoldsDispatchLevel = false;
            dispatchLevel.Release();
        }
    }

    void ThreadManager::RunDPCs(bjit::guest::CallFrame& frame)
    {
        KernelThread& thread = *GetCurrent();
        while (const auto dpc = dpcs.Next())
        {
            const std::array<std::uint32_t, 4> arguments = { dpc->DPC, dpc->Context, dpc->Argument1, dpc->Argument2 };
            RaiseIRQL(thread, DispatchLevel);
            const bjit::guest::CallResult result = frame.Call(dpc->Routine, arguments);
            if (result.Status != bjit::guest::CallStatus::Returned)
            {
                // The thread is ending; it releases the dispatch level as it does.
                return;
            }
            LowerIRQL(thread, 0);
        }
        frame.ExitThread();
    }

    void ThreadManager::ExitCurrent(bjit::guest::CallFrame& frame, std::uint32_t status)
    {
        if (KernelThread* const thread = GetCurrent())
        {
            thread->SetExitStatus(status);
            log.Print(LogCategory::Threads, "ended {}, status 0x{:08X}", thread->GetUniqueID(), status);
        }
        frame.ExitThread();
    }

    void ThreadManager::OnThreadStopped(const bjit::guest::StopInfo& stop)
    {
        std::shared_ptr<KernelThread> ended;
        bool last = false;
        {
            std::scoped_lock lock(mutex);
            const auto it = running.find(stop.Thread);
            if (it == running.end())
            {
                return;
            }
            ended = std::move(it->second);
            running.erase(it);
            byETHREAD.erase(ended->GetETHREAD());
            if (ended->SuspendCount > 0)
            {
                suspended.fetch_sub(1, std::memory_order_release);
            }
            last = !ended->IsSystem() && --titleThreads == 0;
        }
        if (ended->HoldsDispatchLevel)
        {
            ended->HoldsDispatchLevel = false;
            dispatchLevel.Release();
        }
        // Threads that wait on the thread object wake as it ends.
        dispatcher.Signal(ended->GetETHREAD(), 1);
        if (last)
        {
            machine.RequestStop();
        }
        // Without open handles or references, the thread's memory goes with it here.
    }

    bjit::Result<bjit::guest::ThreadStart> ThreadManager::OnThreadAttached(bjit::guest::ThreadID id)
    {
        const ThreadParameters parameters{
            .StackSize = MinimumStackSize,
            .TLSSize = tlsSize,
            .ExtensionSize = 0,
            .UniqueID = NextUniqueID(),
            .System = true,
        };
        auto thread = KernelThread::Create(system, parameters);
        if (!thread)
        {
            return std::unexpected(std::move(thread.error()));
        }
        // XAPI's thread startup fills a thread's TLS from the image's template; an attached
        // thread runs none, so the kernel does.
        const bjit::xbe::File* const image = machine.GetExecutable();
        if (const auto* tls = image && image->GetTLSDirectory() ? &*image->GetTLSDirectory() : nullptr; tls && std::uint64_t(tls->DataEnd) - tls->DataStart + tls->ZeroFillSize <= tlsSize)
        {
            const std::uint32_t data = tls->DataEnd - tls->DataStart;
            std::memcpy(bjit::guest::ToPointer<void>((*thread)->GetTLSData()), bjit::guest::ToPointer<const void>(tls->DataStart), data);
            std::memset(bjit::guest::ToPointer<void>((*thread)->GetTLSData() + data), 0, tls->ZeroFillSize);
            bjit::guest::WriteMarks::Note((*thread)->GetTLSData(), data + tls->ZeroFillSize);
        }
        const bjit::guest::ThreadStart start = (*thread)->PrepareCall(0, {}, ThreadReturnAddress);
        std::scoped_lock lock(mutex);
        (*thread)->HostID = id;
        running.emplace(id, *thread);
        byETHREAD.emplace((*thread)->GetETHREAD(), thread->get());
        log.Print(LogCategory::Threads, "attached {} to host thread", (*thread)->GetUniqueID());
        return start;
    }

    void ThreadManager::OnThreadDetached(bjit::guest::ThreadID id)
    {
        std::shared_ptr<KernelThread> detached;
        {
            std::scoped_lock lock(mutex);
            const auto it = running.find(id);
            if (it == running.end())
            {
                return;
            }
            detached = std::move(it->second);
            running.erase(it);
            byETHREAD.erase(detached->GetETHREAD());
        }
        if (detached->HoldsDispatchLevel)
        {
            detached->HoldsDispatchLevel = false;
            dispatchLevel.Release();
        }
        dispatcher.Signal(detached->GetETHREAD(), 1);
    }

    void ThreadManager::OnStopRequested()
    {
        std::scoped_lock lock(mutex);
        resumed.notify_all();
    }
}
