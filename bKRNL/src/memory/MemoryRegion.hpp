#pragma once

#include "memory/PageAllocator.hpp"
#include "memory/PhysicalMemory.hpp"

#include <bjit/Error.hpp>
#include <bjit/guest/Machine.hpp>

#include <cstdint>
#include <mutex>
#include <optional>

namespace bkrnl
{
    // A fixed range of title addresses the kernel reserves whole, and hands out committed,
    // zeroed runs of pages from, charged to physical memory. Thread-safe.
    class MemoryRegion
    {
    public:
        // A region with a mirror is also seen there, where the host can map it twice.
        MemoryRegion(bjit::guest::Machine& recompiler, PhysicalMemory& physical, bjit::guest::Address base, std::uint32_t size, bjit::guest::Address mirror = 0) noexcept;
        MemoryRegion(const MemoryRegion&) = delete;
        MemoryRegion& operator=(const MemoryRegion&) = delete;
        ~MemoryRegion();

        // Reserves the range, and its mirror where it has one and the host can map it; see
        // mirrored. Fails with AddressInUse when anything is mapped in the range.
        bjit::Result<void> reserve();

        // Whether the region is also seen at its mirror.
        bool mirrored() const noexcept
        {
            return m_Mirrored;
        }

        // Commits pages within bounds, aligned, or returns nothing when the range or physical
        // memory is exhausted.
        std::optional<bjit::guest::Address> allocate(std::uint32_t pages, std::uint32_t alignment, PageRange bounds);

        std::optional<bjit::guest::Address> allocate(std::uint32_t pages)
        {
            return allocate(pages, 0, { 0, 0xFFFFFFFF });
        }

        // Decommits and returns pages that allocate handed out.
        void free(bjit::guest::Address address, std::uint32_t pages);

        bool contains(bjit::guest::Address address) const noexcept
        {
            return address >= m_Base && address - m_Base < m_Size;
        }

    private:
        bjit::guest::Machine& m_Recompiler;
        PhysicalMemory& m_Physical;
        bjit::guest::Address m_Base;
        std::uint32_t m_Size;
        bjit::guest::Address m_Mirror;
        bool m_Reserved = false;
        bool m_Mirrored = false;
        std::mutex m_Mutex;
        PageAllocator m_Pages;
    };
}
