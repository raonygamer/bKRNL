#include "memory/ContiguousMemory.hpp"

#include "memory/AddressSpace.hpp"

#include <algorithm>

namespace bkrnl
{
    bjit::guest::Address ContiguousMemory::Allocate(std::uint32_t size, std::uint32_t lowestPhysical, std::uint32_t highestPhysical, std::uint32_t alignment, std::uint32_t protect)
    {
        if (size == 0 || lowestPhysical > highestPhysical || lowestPhysical >= space::PhysicalSize)
        {
            return 0;
        }
        const std::uint32_t pages = space::PagesFor(size);
        const PageRange bounds{ space::PhysicalBase + lowestPhysical, space::PhysicalBase + std::min(highestPhysical, space::PhysicalSize - 1) };
        const auto address = region.Allocate(pages, std::max(alignment, space::PageSize), bounds);
        if (!address)
        {
            return 0;
        }
        std::scoped_lock lock(mutex);
        allocations.emplace(*address, Allocation{ pages, protect });
        return *address;
    }

    bool ContiguousMemory::Free(bjit::guest::Address address)
    {
        std::uint32_t pages;
        {
            std::scoped_lock lock(mutex);
            const auto it = allocations.find(address);
            if (it == allocations.end())
            {
                return false;
            }
            pages = it->second.Pages;
            allocations.erase(it);
        }
        region.Free(address, pages);
        return true;
    }

    bool ContiguousMemory::Query(bjit::guest::Address address, std::uint32_t& size, std::uint32_t& protect) const
    {
        std::scoped_lock lock(mutex);
        const auto it = allocations.find(address);
        if (it == allocations.end())
        {
            return false;
        }
        size = it->second.Pages * space::PageSize;
        protect = it->second.Protect;
        return true;
    }

    ContiguousMemory::Allocation* ContiguousMemory::Containing(bjit::guest::Address address)
    {
        auto it = allocations.upper_bound(address);
        if (it == allocations.begin())
        {
            return nullptr;
        }
        --it;
        return address - it->first < it->second.Pages * space::PageSize ? &it->second : nullptr;
    }

    const ContiguousMemory::Allocation* ContiguousMemory::Containing(bjit::guest::Address address) const
    {
        return const_cast<ContiguousMemory*>(this)->Containing(address);
    }

    bool ContiguousMemory::SetProtect(bjit::guest::Address address, std::uint32_t protect)
    {
        std::scoped_lock lock(mutex);
        Allocation* allocation = Containing(address);
        if (!allocation)
        {
            return false;
        }
        allocation->Protect = protect;
        return true;
    }

    std::uint32_t ContiguousMemory::ProtectAt(bjit::guest::Address address) const
    {
        std::scoped_lock lock(mutex);
        const Allocation* allocation = Containing(address);
        return allocation ? allocation->Protect : 0;
    }
}
