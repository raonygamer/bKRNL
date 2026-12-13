#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstdint>
#include <map>
#include <optional>

namespace bkrnl
{
    /// A range of addresses an allocation must lie within.
    struct PageRange
    {
        bjit::guest::Address Low; ///< The lowest address.
        /// The highest address, inclusive, so that a range can reach the end of the 32-bit space.
        bjit::guest::Address High;
    };

    /// Hands out runs of pages from a fixed range of addresses.
    ///
    /// Bookkeeping only: the owner maps and commits. Free runs are kept by start, coalesced, so
    /// allocation is a first-fit walk over the free runs and freeing is logarithmic.
    ///
    /// @note Not thread-safe: the owner locks.
    class PageAllocator
    {
    public:
        /// Makes an allocator whose range is all free.
        ///
        /// @param rangeBase The range's first address, page-aligned.
        /// @param rangePages The range's pages.
        PageAllocator(bjit::guest::Address rangeBase, std::uint32_t rangePages);

        /// Takes a run of pages from the lowest or, top down, the highest free run that fits.
        ///
        /// @param pages The pages wanted.
        /// @param alignment The alignment of the run's first address, in bytes; below a page
        ///        means a page.
        /// @param bounds The addresses the run must lie within.
        /// @param topDown Whether to take the highest run that fits rather than the lowest.
        /// @return The run's first address, or nothing when @p pages is 0 or no free run
        ///         within @p bounds fits.
        std::optional<bjit::guest::Address> Allocate(std::uint32_t pages, std::uint32_t alignment, PageRange bounds, bool topDown = false);
        /// Takes the pages at an address, which must all be free.
        ///
        /// @param address The first page's address.
        /// @param pages The pages.
        /// @return False, with nothing taken, when @p address is outside the range or not on a
        ///         page, @p pages is 0, or any of the pages is taken.
        bool AllocateAt(bjit::guest::Address address, std::uint32_t pages);
        /// Returns pages Allocate or AllocateAt took, coalescing them with their free
        /// neighbours.
        ///
        /// @param address The first page's address.
        /// @param pages The pages; 0 does nothing.
        void Free(bjit::guest::Address address, std::uint32_t pages);

        /// Counts the free pages from an address on, up to the next taken page.
        ///
        /// @param address The address.
        /// @return The free pages, or 0 when the page at @p address is taken or outside the range.
        std::uint32_t FreePagesAt(bjit::guest::Address address) const;

        /// @return The range's first address.
        bjit::guest::Address GetBase() const noexcept
        {
            return base;
        }

        /// @return The range's pages.
        std::uint32_t GetPageCount() const noexcept
        {
            return pageCount;
        }

    private:
        bjit::guest::Address base; ///< The range's first address.
        std::uint32_t pageCount;   ///< The range's pages.
        /// Free runs: first page index to page count.
        std::map<std::uint32_t, std::uint32_t> free;
    };
}
