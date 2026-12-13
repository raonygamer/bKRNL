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
    /// A fixed range of title addresses the kernel reserves whole, and hands out committed,
    /// zeroed runs of pages from, charged to physical memory.
    ///
    /// @note Thread-safe.
    class MemoryRegion
    {
    public:
        /// Makes a region that has reserved nothing yet: see Reserve.
        ///
        /// @param guestMachine The machine whose memory it reserves, which must outlive it.
        /// @param physicalMemory The budget its pages are charged to, which must outlive it.
        /// @param regionBase The range's first address, page-aligned.
        /// @param regionSize The range's bytes, a multiple of the page size.
        /// @param mirrorBase Where the region is also seen, where the host can map it twice,
        ///        or 0 for no mirror.
        MemoryRegion(bjit::guest::Machine& guestMachine, PhysicalMemory& physicalMemory, bjit::guest::Address regionBase, std::uint32_t regionSize, bjit::guest::Address mirrorBase = 0) noexcept;
        MemoryRegion(const MemoryRegion&) = delete;
        MemoryRegion& operator=(const MemoryRegion&) = delete;
        /// Releases the range where Reserve reserved it.
        ~MemoryRegion();

        /// Reserves the range, and its mirror where it has one and the host can map it; see
        /// IsMirrored. Where the mirrored reservation fails, it reserves the range alone.
        ///
        /// @return Nothing, or AddressInUse when anything is mapped in the range.
        bjit::Result<void> Reserve();

        /// @return Whether the region is also seen at its mirror.
        bool IsMirrored() const noexcept
        {
            return mirrored;
        }

        /// Commits a run of pages.
        ///
        /// @param pageCount The pages wanted.
        /// @param alignment The alignment of the run's first address, in bytes; below a page
        ///        means a page.
        /// @param bounds The addresses the run must lie within.
        /// @return The run's first address, or nothing when the range within @p bounds or
        ///         physical memory is exhausted, or committing fails; nothing is charged then.
        std::optional<bjit::guest::Address> Allocate(std::uint32_t pageCount, std::uint32_t alignment, PageRange bounds);

        /// Commits a run of pages anywhere in the region.
        ///
        /// @param pageCount The pages wanted.
        /// @return The run's first address, or nothing when the region or physical memory is
        ///         exhausted.
        std::optional<bjit::guest::Address> Allocate(std::uint32_t pageCount)
        {
            return Allocate(pageCount, 0, { 0, 0xFFFFFFFF });
        }

        /// Decommits and returns pages that Allocate handed out, and their charge.
        ///
        /// @param address The first page's address.
        /// @param pageCount The pages.
        void Free(bjit::guest::Address address, std::uint32_t pageCount);

        /// @param address A title address.
        /// @return Whether @p address lies in the region's range.
        bool Contains(bjit::guest::Address address) const noexcept
        {
            return address >= base && address - base < size;
        }

    private:
        bjit::guest::Machine& machine; ///< The machine whose memory the region reserves.
        PhysicalMemory& physical;      ///< The budget its pages are charged to.
        bjit::guest::Address base;     ///< The range's first address.
        std::uint32_t size;            ///< The range's bytes.
        bjit::guest::Address mirror;   ///< Where the region is also seen, or 0.
        bool reserved = false;         ///< Whether Reserve reserved the range.
        bool mirrored = false;         ///< Whether the range is also seen at its mirror.
        std::mutex mutex;              ///< Guards pages.
        PageAllocator pages;           ///< Which of the range's pages are taken.
    };
}
