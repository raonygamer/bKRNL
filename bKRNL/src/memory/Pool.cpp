#include "memory/Pool.hpp"

#include "memory/AddressSpace.hpp"

namespace bkrnl
{
    bjit::guest::Address Pool::Allocate(std::uint32_t size)
    {
        if (size > LargestSmall)
        {
            const std::uint32_t pages = space::PagesFor(size);
            const auto address = region.Allocate(pages);
            if (!address)
            {
                return 0;
            }
            std::scoped_lock lock(mutex);
            largeBlocks.emplace(*address, pages);
            return *address;
        }
        const std::size_t sizeClass = size == 0 ? 0 : (size - 1) / Granularity;
        std::unique_lock lock(mutex);
        std::vector<bjit::guest::Address>& freeList = freeBlocks[sizeClass];
        if (freeList.empty())
        {
            lock.unlock();
            const auto page = region.Allocate(1);
            if (!page)
            {
                return 0;
            }
            lock.lock();
            pageClass.emplace(*page, static_cast<std::uint16_t>(sizeClass));
            const std::uint32_t blockBytes = static_cast<std::uint32_t>(sizeClass + 1) * Granularity;
            const std::uint32_t blocks = space::PageSize / blockBytes;
            freeList.reserve(freeList.size() + blocks);
            // Pushed in reverse, so that blocks are handed out in address order.
            for (std::uint32_t i = blocks; i-- > 0;)
            {
                freeList.push_back(*page + i * blockBytes);
            }
        }
        const bjit::guest::Address block = freeList.back();
        freeList.pop_back();
        return block;
    }

    bool Pool::Free(bjit::guest::Address address)
    {
        std::unique_lock lock(mutex);
        if (const auto large = largeBlocks.find(address); large != largeBlocks.end())
        {
            const std::uint32_t pages = large->second;
            largeBlocks.erase(large);
            lock.unlock();
            region.Free(address, pages);
            return true;
        }
        const auto page = pageClass.find(space::AlignDown(address, space::PageSize));
        if (page == pageClass.end() || (address % space::PageSize) % ((page->second + 1u) * Granularity) != 0)
        {
            return false;
        }
        freeBlocks[page->second].push_back(address);
        return true;
    }

    std::uint32_t Pool::BlockSize(bjit::guest::Address address) const
    {
        std::scoped_lock lock(mutex);
        if (const auto large = largeBlocks.find(address); large != largeBlocks.end())
        {
            return large->second * space::PageSize;
        }
        const auto page = pageClass.find(space::AlignDown(address, space::PageSize));
        return page == pageClass.end() ? 0 : (page->second + 1u) * Granularity;
    }
}
