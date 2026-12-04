#include "threads/ThreadManager.hpp"

#include "Status.hpp"

#include <algorithm>
#include <array>

namespace bkrnl
{
    namespace
    {
        // Threads return here from their start routine. It lies in the flash ROM window, which
        // titles never execute, next to bJIT's own thread exit address.
        constexpr bjit::Address s_ThreadReturnAddress = 0xFFFFFFE0;
        constexpr std::uint32_t s_MinimumStackSize = 0x10000;
        constexpr std::uint32_t s_StatusNotImplemented = 0xC0000002;

        namespace ordinal
        {
            constexpr std::uint32_t PsCreateSystemThreadEx = 255;
            constexpr std::uint32_t PsTerminateSystemThread = 258;
        }
    }

    void ThreadManager::bindExports(ExportTable& exports)
    {
        exports.bindInternal(s_ThreadReturnAddress, bjit::CallingConvention::Cdecl, 0, [this](bjit::CallFrame& frame)
        {
            exitCurrent(frame, frame.registerValue(bjit::Register::EAX));
        });
        exports.bind(ordinal::PsCreateSystemThreadEx, bjit::CallingConvention::Stdcall, 10, [this](bjit::CallFrame& frame)
        {
            createSystemThread(frame);
        });
        exports.bind(ordinal::PsTerminateSystemThread, bjit::CallingConvention::Stdcall, 1, [this](bjit::CallFrame& frame)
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
        const bool createSuspended = (frame.argument(7) & 0xFF) != 0;
        const bjit::Address systemRoutine = frame.argument(9);
        if (createSuspended)
        {
            // Needs NtResumeThread, which is not implemented yet.
            frame.returns(s_StatusNotImplemented);
            return;
        }

        const ThreadParameters parameters{
            .StackSize = std::max(frame.argument(2), s_MinimumStackSize),
            .TLSSize = frame.argument(3),
            .ExtensionSize = frame.argument(1),
            .UniqueID = nextUniqueID(),
        };
        // The system routine, XAPI's thread startup, calls the start routine itself.
        const std::array<std::uint32_t, 2> systemArguments = { startRoutine, startContext };
        auto thread = systemRoutine != 0 ? start(parameters, systemRoutine, systemArguments) : start(parameters, startRoutine, std::span(systemArguments).subspan(1));
        if (!thread)
        {
            frame.returns(bjit::ErrorCode::OutOfMemory == thread.error().Code ? status::InsufficientResources : status::InvalidParameter);
            return;
        }
        if (handleOut != 0)
        {
            bjit::store(handleOut, m_Handles.insert(*thread));
        }
        if (idOut != 0)
        {
            bjit::store(idOut, (*thread)->uniqueID());
        }
        frame.returns(status::Success);
    }

    bjit::Result<std::shared_ptr<KernelThread>> ThreadManager::start(const ThreadParameters& parameters, bjit::Address routine, std::span<const std::uint32_t> arguments)
    {
        auto thread = KernelThread::create(m_Recompiler, parameters);
        if (!thread)
        {
            return thread;
        }
        const bjit::ThreadStart start = (*thread)->prepareCall(routine, arguments, s_ThreadReturnAddress);
        // Held across the start, so that a thread that ends at once finds itself registered.
        std::scoped_lock lock(m_Mutex);
        auto id = m_Recompiler.startThread(start);
        if (!id)
        {
            return std::unexpected(std::move(id.error()));
        }
        m_Running.emplace(*id, *thread);
        return thread;
    }

    void ThreadManager::onThreadStopped(const bjit::StopInfo& stop)
    {
        std::shared_ptr<KernelThread> ended;
        std::scoped_lock lock(m_Mutex);
        const auto it = m_Running.find(stop.Thread);
        if (it != m_Running.end())
        {
            // Released after the lock: without open handles, the thread's memory goes with it.
            ended = std::move(it->second);
            m_Running.erase(it);
        }
    }

    std::shared_ptr<KernelThread> ThreadManager::current() const
    {
        std::scoped_lock lock(m_Mutex);
        const auto it = m_Running.find(bjit::Recompiler::currentThread());
        return it == m_Running.end() ? nullptr : it->second;
    }

    void ThreadManager::exitCurrent(bjit::CallFrame& frame, std::uint32_t status) const
    {
        if (const auto thread = current())
        {
            thread->setExitStatus(status);
        }
        frame.exitThread();
    }

    std::uint32_t ThreadManager::nextUniqueID() noexcept
    {
        return m_NextUniqueID.fetch_add(4);
    }
}
