#include "memory/Pool.hpp"

#include "memory/AddressSpace.hpp"

namespace bkrnl
{
    bjit::guest::Address Pool::allocate(std::uint32_t size)
    {
        if (size > s_LargestSmall)
        {
            const std::uint32_t pages = space::pagesFor(size);
            const auto address = m_Region.allocate(pages);
            if (!address)
            {
                return 0;
            }
            std::scoped_lock lock(m_Mutex);
            m_LargeBlocks.emplace(*address, pages);
            return *address;
        }
        const std::size_t sizeClass = size == 0 ? 0 : (size - 1) / s_Granularity;
        std::unique_lock lock(m_Mutex);
        std::vector<bjit::guest::Address>& freeBlocks = m_FreeBlocks[sizeClass];
        if (freeBlocks.empty())
        {
            lock.unlock();
            const auto page = m_Region.allocate(1);
            if (!page)
            {
                return 0;
            }
            lock.lock();
            m_PageClass.emplace(*page, static_cast<std::uint16_t>(sizeClass));
            const std::uint32_t blockBytes = static_cast<std::uint32_t>(sizeClass + 1) * s_Granularity;
            const std::uint32_t blocks = space::PageSize / blockBytes;
            freeBlocks.reserve(freeBlocks.size() + blocks);
            // Pushed in reverse, so that blocks are handed out in address order.
            for (std::uint32_t i = blocks; i-- > 0;)
            {
                freeBlocks.push_back(*page + i * blockBytes);
            }
        }
        const bjit::guest::Address block = freeBlocks.back();
        freeBlocks.pop_back();
        return block;
    }

    bool Pool::free(bjit::guest::Address address)
    {
        std::unique_lock lock(m_Mutex);
        if (const auto large = m_LargeBlocks.find(address); large != m_LargeBlocks.end())
        {
            const std::uint32_t pages = large->second;
            m_LargeBlocks.erase(large);
            lock.unlock();
            m_Region.free(address, pages);
            return true;
        }
        const auto page = m_PageClass.find(space::alignDown(address, space::PageSize));
        if (page == m_PageClass.end() || (address % space::PageSize) % ((page->second + 1u) * s_Granularity) != 0)
        {
            return false;
        }
        m_FreeBlocks[page->second].push_back(address);
        return true;
    }

    std::uint32_t Pool::blockSize(bjit::guest::Address address) const
    {
        std::scoped_lock lock(m_Mutex);
        if (const auto large = m_LargeBlocks.find(address); large != m_LargeBlocks.end())
        {
            return large->second * space::PageSize;
        }
        const auto page = m_PageClass.find(space::alignDown(address, space::PageSize));
        return page == m_PageClass.end() ? 0 : (page->second + 1u) * s_Granularity;
    }
}
