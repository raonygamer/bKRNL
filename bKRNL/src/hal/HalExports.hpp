#pragma once

#include "Log.hpp"
#include "exports/ExportTable.hpp"
#include "memory/KernelData.hpp"
#include "threads/ThreadManager.hpp"

#include <bkrnl/Kernel.hpp>

#include <bjit/Recompiler.hpp>

#include <atomic>

namespace bkrnl
{
    struct SystemSettings
    {
        bool Widescreen;
        SpeakerLayout Speakers;
    };

    // The hardware abstraction layer and the system's data exports: the console's
    // identity, AV and interrupt setup, shutdown, non-volatile settings and timing. Bound
    // devices are those the title reaches through the kernel; the GPU and audio hardware
    // stay with the libraries that replace the title's own drivers.
    class HalExports
    {
    public:
        HalExports(bjit::Recompiler& recompiler, ThreadManager& threads, const Log& log, SystemSettings settings) noexcept :
            m_Recompiler(recompiler),
            m_Threads(threads),
            m_Log(log),
            m_Widescreen(settings.Widescreen),
            m_Speakers(settings.Speakers)
        {
        }

        void setSpeakers(SpeakerLayout speakers) noexcept
        {
            m_Speakers.store(speakers, std::memory_order_relaxed);
        }

        // Lays out the data exports in kernel data.
        void initialize(KernelData& data);
        void bind(ExportTable& exports);

    private:
        std::uint32_t videoFlags() const noexcept;
        std::uint32_t audioFlags() const noexcept;
        std::uint32_t querySetting(std::uint32_t index, bjit::Address type, bjit::Address value, std::uint32_t length, bjit::Address resultLength) const;
        // Ends the title, as returning to the dashboard or a fatal error does.
        void shutDown(bjit::CallFrame& frame, std::string_view reason);

        bjit::Recompiler& m_Recompiler;
        ThreadManager& m_Threads;
        const Log& m_Log;
        const bool m_Widescreen;
        std::atomic<SpeakerLayout> m_Speakers;
        std::atomic<bjit::Address> m_SavedDataAddress = 0;

        bjit::Address m_HardwareInfo = 0;
        bjit::Address m_KernelVersion = 0;
        bjit::Address m_ImageFileName = 0;
        bjit::Address m_LaunchDataPage = 0;
        bjit::Address m_DiskCachePartitionCount = 0;
        bjit::Address m_BootVideoMode = 0;
        bjit::Address m_IDEChannel = 0;
        bjit::Address m_HardDiskKey = 0;
        bjit::Address m_SignatureKey = 0;
        bjit::Address m_AlternateSignatureKeys = 0;
    };
}
