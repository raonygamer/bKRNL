#include "memory/ContiguousMemory.hpp"

#include "memory/AddressSpace.hpp"

#include <algorithm>

namespace bkrnl
{
    bjit::guest::Address ContiguousMemory::allocate(std::uint32_t size, std::uint32_t lowestPhysical, std::uint32_t highestPhysical, std::uint32_t alignment, std::uint32_t protect)
    {
        if (size == 0 || lowestPhysical > highestPhysical || lowestPhysical >= space::PhysicalSize)
        {
            return 0;
        }
        const std::uint32_t pages = space::pagesFor(size);
        const PageRange bounds{ space::PhysicalBase + lowestPhysical, space::PhysicalBase + std::min(highestPhysical, space::PhysicalSize - 1) };
        const auto address = m_Region.allocate(pages, std::max(alignment, space::PageSize), bounds);
        if (!address)
        {
            return 0;
        }
        std::scoped_lock lock(m_Mutex);
        m_Allocations.emplace(*address, Allocation{ pages, protect });
        return *address;
    }

    bool ContiguousMemory::free(bjit::guest::Address address)
    {
        std::uint32_t pages;
        {
            std::scoped_lock lock(m_Mutex);
            const auto it = m_Allocations.find(address);
            if (it == m_Allocations.end())
            {
                return false;
            }
            pages = it->second.Pages;
            m_Allocations.erase(it);
        }
        m_Region.free(address, pages);
        return true;
    }

    bool ContiguousMemory::query(bjit::guest::Address address, std::uint32_t& size, std::uint32_t& protect) const
    {
        std::scoped_lock lock(m_Mutex);
        const auto it = m_Allocations.find(address);
        if (it == m_Allocations.end())
        {
            return false;
        }
        size = it->second.Pages * space::PageSize;
        protect = it->second.Protect;
        return true;
    }

    ContiguousMemory::Allocation* ContiguousMemory::containing(bjit::guest::Address address)
    {
        auto it = m_Allocations.upper_bound(address);
        if (it == m_Allocations.begin())
        {
            return nullptr;
        }
        --it;
        return address - it->first < it->second.Pages * space::PageSize ? &it->second : nullptr;
    }

    const ContiguousMemory::Allocation* ContiguousMemory::containing(bjit::guest::Address address) const
    {
        return const_cast<ContiguousMemory*>(this)->containing(address);
    }

    bool ContiguousMemory::setProtect(bjit::guest::Address address, std::uint32_t protect)
    {
        std::scoped_lock lock(m_Mutex);
        Allocation* allocation = containing(address);
        if (!allocation)
        {
            return false;
        }
        allocation->Protect = protect;
        return true;
    }

    std::uint32_t ContiguousMemory::protectAt(bjit::guest::Address address) const
    {
        std::scoped_lock lock(m_Mutex);
        const Allocation* allocation = containing(address);
        return allocation ? allocation->Protect : 0;
    }
}
