#include "memory/PageAllocator.hpp"

#include "memory/AddressSpace.hpp"

#include <algorithm>

namespace bkrnl
{
    PageAllocator::PageAllocator(bjit::guest::Address rangeBase, std::uint32_t rangePages) :
        base(rangeBase),
        pageCount(rangePages)
    {
        if (rangePages != 0)
        {
            free.emplace(0, rangePages);
        }
    }

    std::optional<bjit::guest::Address> PageAllocator::Allocate(std::uint32_t pages, std::uint32_t alignment, PageRange bounds, bool topDown)
    {
        if (pages == 0 || bounds.High < base)
        {
            return std::nullopt;
        }
        const std::uint64_t alignPages = std::max<std::uint32_t>(alignment / space::PageSize, 1);
        // Bounds in page indices, inclusive.
        const std::uint64_t lowPage = bounds.Low <= base ? 0 : space::AlignUp(bounds.Low - base, space::PageSize) / space::PageSize;
        const std::uint64_t highPage = std::min<std::uint64_t>((std::uint64_t(bounds.High) - base + 1) / space::PageSize, pageCount);
        if (lowPage + pages > highPage)
        {
            return std::nullopt;
        }
        // Alignment is of addresses, so it accounts for the base's own alignment.
        const std::uint64_t basePage = base / space::PageSize;
        const auto take = [&](std::uint64_t first) -> bjit::guest::Address
        {
            auto run = std::prev(free.upper_bound(static_cast<std::uint32_t>(first)));
            const std::uint32_t runFirst = run->first;
            const std::uint32_t runCount = run->second;
            free.erase(run);
            if (first > runFirst)
            {
                free.emplace(runFirst, static_cast<std::uint32_t>(first - runFirst));
            }
            const std::uint64_t end = first + pages;
            if (end < std::uint64_t(runFirst) + runCount)
            {
                free.emplace(static_cast<std::uint32_t>(end), static_cast<std::uint32_t>(runFirst + runCount - end));
            }
            return base + static_cast<bjit::guest::Address>(first * space::PageSize);
        };

        if (!topDown)
        {
            for (const auto& [first, count] : free)
            {
                const std::uint64_t start = std::max<std::uint64_t>(first, lowPage);
                const std::uint64_t aligned = space::AlignUp(basePage + start, alignPages) - basePage;
                const std::uint64_t end = std::min<std::uint64_t>(std::uint64_t(first) + count, highPage);
                if (aligned + pages <= end)
                {
                    return take(aligned);
                }
                if (first >= highPage)
                {
                    break;
                }
            }
            return std::nullopt;
        }
        for (auto it = free.rbegin(); it != free.rend(); ++it)
        {
            const auto& [first, count] = *it;
            const std::uint64_t end = std::min<std::uint64_t>(std::uint64_t(first) + count, highPage);
            const std::uint64_t start = std::max<std::uint64_t>(first, lowPage);
            if (end < pages + start)
            {
                if (end <= lowPage)
                {
                    break;
                }
                continue;
            }
            const std::uint64_t aligned = (basePage + end - pages) / alignPages * alignPages - basePage;
            if (aligned >= start && aligned + pages <= end)
            {
                return take(aligned);
            }
        }
        return std::nullopt;
    }

    bool PageAllocator::AllocateAt(bjit::guest::Address address, std::uint32_t pages)
    {
        if (address < base || (address - base) % space::PageSize != 0 || pages == 0)
        {
            return false;
        }
        const std::uint64_t first = (address - base) / space::PageSize;
        auto run = free.upper_bound(static_cast<std::uint32_t>(first));
        if (run == free.begin())
        {
            return false;
        }
        --run;
        if (first + pages > std::uint64_t(run->first) + run->second)
        {
            return false;
        }
        const std::uint32_t runFirst = run->first;
        const std::uint32_t runCount = run->second;
        free.erase(run);
        if (first > runFirst)
        {
            free.emplace(runFirst, static_cast<std::uint32_t>(first - runFirst));
        }
        const std::uint64_t end = first + pages;
        if (end < std::uint64_t(runFirst) + runCount)
        {
            free.emplace(static_cast<std::uint32_t>(end), static_cast<std::uint32_t>(runFirst + runCount - end));
        }
        return true;
    }

    void PageAllocator::Free(bjit::guest::Address address, std::uint32_t pages)
    {
        if (pages == 0)
        {
            return;
        }
        std::uint32_t first = (address - base) / space::PageSize;
        std::uint32_t count = pages;
        auto next = free.lower_bound(first);
        if (next != free.end() && next->first == first + count)
        {
            count += next->second;
            next = free.erase(next);
        }
        if (next != free.begin())
        {
            auto previous = std::prev(next);
            if (previous->first + previous->second == first)
            {
                first = previous->first;
                count += previous->second;
                free.erase(previous);
            }
        }
        free.emplace(first, count);
    }

    std::uint32_t PageAllocator::FreePagesAt(bjit::guest::Address address) const
    {
        if (address < base)
        {
            return 0;
        }
        const std::uint64_t page = (address - base) / space::PageSize;
        auto run = free.upper_bound(static_cast<std::uint32_t>(page));
        if (run == free.begin())
        {
            return 0;
        }
        --run;
        const std::uint64_t end = std::uint64_t(run->first) + run->second;
        return page < end ? static_cast<std::uint32_t>(end - page) : 0;
    }
}
