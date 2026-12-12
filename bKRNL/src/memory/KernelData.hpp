#pragma once

#include <bjit/Error.hpp>
#include <bjit/guest/Machine.hpp>

#include <cstdint>
#include <mutex>

namespace bkrnl
{
    // The kernel's variables that titles read: data exports and the structures they point
    // to, in the first megabyte of physical memory as on the Xbox. Committed at once and
    // never freed. Thread-safe.
    class KernelData
    {
    public:
        explicit KernelData(bjit::guest::Machine& recompiler) noexcept :
            m_Recompiler(recompiler)
        {
        }

        KernelData(const KernelData&) = delete;
        KernelData& operator=(const KernelData&) = delete;
        ~KernelData();

        // Reserves the area, also seen in the write-combined view where the host can map
        // it twice; see mirrored.
        bjit::Result<void> reserve();

        bool mirrored() const noexcept
        {
            return m_Mirrored;
        }

        // Zeroed bytes; throws std::bad_alloc when the area is exhausted, which only a bug
        // in the kernel can cause.
        bjit::guest::Address allocate(std::uint32_t size, std::uint32_t alignment = 8);

    private:
        bjit::guest::Machine& m_Recompiler;
        bool m_Reserved = false;
        bool m_Mirrored = false;
        std::mutex m_Mutex;
        bjit::guest::Address m_Next = 0;
    };
}
