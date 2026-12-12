#include "memory/PageAllocator.hpp"

#include "memory/AddressSpace.hpp"

#include <algorithm>

namespace bkrnl
{
    PageAllocator::PageAllocator(bjit::guest::Address base, std::uint32_t pageCount) :
        m_Base(base),
        m_PageCount(pageCount)
    {
        if (pageCount != 0)
        {
            m_Free.emplace(0, pageCount);
        }
    }

    std::optional<bjit::guest::Address> PageAllocator::allocate(std::uint32_t pages, std::uint32_t alignment, PageRange bounds, bool topDown)
    {
        if (pages == 0 || bounds.High < m_Base)
        {
            return std::nullopt;
        }
        const std::uint64_t alignPages = std::max<std::uint32_t>(alignment / space::PageSize, 1);
        // Bounds in page indices, inclusive.
        const std::uint64_t lowPage = bounds.Low <= m_Base ? 0 : space::alignUp(bounds.Low - m_Base, space::PageSize) / space::PageSize;
        const std::uint64_t highPage = std::min<std::uint64_t>((std::uint64_t(bounds.High) - m_Base + 1) / space::PageSize, m_PageCount);
        if (lowPage + pages > highPage)
        {
            return std::nullopt;
        }
        // Alignment is of addresses, so it accounts for the base's own alignment.
        const std::uint64_t basePage = m_Base / space::PageSize;
        const auto take = [&](std::uint64_t first) -> bjit::guest::Address
        {
            auto run = std::prev(m_Free.upper_bound(static_cast<std::uint32_t>(first)));
            const std::uint32_t runFirst = run->first;
            const std::uint32_t runCount = run->second;
            m_Free.erase(run);
            if (first > runFirst)
            {
                m_Free.emplace(runFirst, static_cast<std::uint32_t>(first - runFirst));
            }
            const std::uint64_t end = first + pages;
            if (end < std::uint64_t(runFirst) + runCount)
            {
                m_Free.emplace(static_cast<std::uint32_t>(end), static_cast<std::uint32_t>(runFirst + runCount - end));
            }
            return m_Base + static_cast<bjit::guest::Address>(first * space::PageSize);
        };

        if (!topDown)
        {
            for (const auto& [first, count] : m_Free)
            {
                const std::uint64_t start = std::max<std::uint64_t>(first, lowPage);
                const std::uint64_t aligned = space::alignUp(basePage + start, alignPages) - basePage;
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
        for (auto it = m_Free.rbegin(); it != m_Free.rend(); ++it)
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

    bool PageAllocator::allocateAt(bjit::guest::Address address, std::uint32_t pages)
    {
        if (address < m_Base || (address - m_Base) % space::PageSize != 0 || pages == 0)
        {
            return false;
        }
        const std::uint64_t first = (address - m_Base) / space::PageSize;
        auto run = m_Free.upper_bound(static_cast<std::uint32_t>(first));
        if (run == m_Free.begin())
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
        m_Free.erase(run);
        if (first > runFirst)
        {
            m_Free.emplace(runFirst, static_cast<std::uint32_t>(first - runFirst));
        }
        const std::uint64_t end = first + pages;
        if (end < std::uint64_t(runFirst) + runCount)
        {
            m_Free.emplace(static_cast<std::uint32_t>(end), static_cast<std::uint32_t>(runFirst + runCount - end));
        }
        return true;
    }

    void PageAllocator::free(bjit::guest::Address address, std::uint32_t pages)
    {
        if (pages == 0)
        {
            return;
        }
        std::uint32_t first = (address - m_Base) / space::PageSize;
        std::uint32_t count = pages;
        auto next = m_Free.lower_bound(first);
        if (next != m_Free.end() && next->first == first + count)
        {
            count += next->second;
            next = m_Free.erase(next);
        }
        if (next != m_Free.begin())
        {
            auto previous = std::prev(next);
            if (previous->first + previous->second == first)
            {
                first = previous->first;
                count += previous->second;
                m_Free.erase(previous);
            }
        }
        m_Free.emplace(first, count);
    }

    std::uint32_t PageAllocator::freePagesAt(bjit::guest::Address address) const
    {
        if (address < m_Base)
        {
            return 0;
        }
        const std::uint64_t page = (address - m_Base) / space::PageSize;
        auto run = m_Free.upper_bound(static_cast<std::uint32_t>(page));
        if (run == m_Free.begin())
        {
            return 0;
        }
        --run;
        const std::uint64_t end = std::uint64_t(run->first) + run->second;
        return page < end ? static_cast<std::uint32_t>(end - page) : 0;
    }
}
