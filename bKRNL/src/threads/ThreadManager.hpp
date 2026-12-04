#pragma once

#include "exports/ExportTable.hpp"
#include "objects/HandleTable.hpp"
#include "threads/KernelThread.hpp"

#include <bjit/Recompiler.hpp>

#include <atomic>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>

namespace bkrnl
{
    // Creates and ends the title's threads, each a bJIT title thread with the Xbox kernel's
    // structures, and keeps them alive while they run.
    class ThreadManager
    {
    public:
        ThreadManager(bjit::Recompiler& recompiler, HandleTable& handles) noexcept :
            m_Recompiler(recompiler),
            m_Handles(handles)
        {
        }

        void bindExports(ExportTable& exports);

        // Creates a thread that calls routine with arguments, as stdcall, and ends with its
        // result as exit status.
        bjit::Result<std::shared_ptr<KernelThread>> start(const ThreadParameters& parameters, bjit::Address routine, std::span<const std::uint32_t> arguments);

        // Called by the recompiler on the thread that stopped.
        void onThreadStopped(const bjit::StopInfo& stop);

    private:
        std::shared_ptr<KernelThread> current() const;
        void exitCurrent(bjit::CallFrame& frame, std::uint32_t status) const;
        std::uint32_t nextUniqueID() noexcept;

        void createSystemThread(bjit::CallFrame& frame);

        bjit::Recompiler& m_Recompiler;
        HandleTable& m_Handles;
        mutable std::mutex m_Mutex;
        std::unordered_map<bjit::ThreadID, std::shared_ptr<KernelThread>> m_Running;
        std::atomic<std::uint32_t> m_NextUniqueID = 0x10;
    };
}
