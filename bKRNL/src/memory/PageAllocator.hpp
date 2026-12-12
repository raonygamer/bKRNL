#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstdint>
#include <map>
#include <optional>

namespace bkrnl
{
    struct PageRange
    {
        bjit::guest::Address Low;
        // Inclusive, so that a range can reach the end of the 32-bit space.
        bjit::guest::Address High;
    };

    // Hands out runs of pages from a fixed range of addresses. Bookkeeping only: the owner
    // maps and commits. Free runs are kept by start, coalesced, so allocation is a first-fit
    // walk over the free runs and freeing is logarithmic. Not thread-safe.
    class PageAllocator
    {
    public:
        PageAllocator(bjit::guest::Address base, std::uint32_t pageCount);

        // Takes pages whose first address is a multiple of alignment, within bounds, from the
        // lowest or, top down, the highest free run that fits.
        std::optional<bjit::guest::Address> allocate(std::uint32_t pages, std::uint32_t alignment, PageRange bounds, bool topDown = false);
        // Takes the pages at address, which must all be free.
        bool allocateAt(bjit::guest::Address address, std::uint32_t pages);
        void free(bjit::guest::Address address, std::uint32_t pages);

        // The free pages from address on, up to the next taken page; zero when it is taken.
        std::uint32_t freePagesAt(bjit::guest::Address address) const;

        bjit::guest::Address base() const noexcept
        {
            return m_Base;
        }

        std::uint32_t pageCount() const noexcept
        {
            return m_PageCount;
        }

    private:
        bjit::guest::Address m_Base;
        std::uint32_t m_PageCount;
        // Free runs: first page index to page count.
        std::map<std::uint32_t, std::uint32_t> m_Free;
    };
}
