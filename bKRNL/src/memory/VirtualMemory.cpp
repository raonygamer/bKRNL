#include "memory/VirtualMemory.hpp"

#include "Status.hpp"
#include "memory/AddressSpace.hpp"

#include <algorithm>

namespace bkrnl
{
    namespace
    {
        /// The pages of the allocation granularity.
        constexpr std::uint32_t GranularityPages = space::AllocationGranularity / space::PageSize;
        /// The protection modifiers: PAGE_GUARD, PAGE_NOCACHE and PAGE_WRITECOMBINE.
        constexpr std::uint32_t ModifierMask = 0x100 | 0x200 | 0x400;
        /// The addresses titles allocate virtual memory in, inclusive.
        constexpr PageRange UserRange{ space::UserBase, space::UserEnd - 1 };
    }

    bool memory::IsValidProtect(std::uint32_t protect) noexcept
    {
        const std::uint32_t access = protect & ~ModifierMask;
        return access != 0 && (access & (access - 1)) == 0 && access <= 0x80;
    }

    VirtualMemory::VirtualMemory(bjit::guest::Machine& guestMachine, PhysicalMemory& physicalMemory) :
        machine(guestMachine),
        physical(physicalMemory),
        space(space::UserBase, (space::UserEnd - space::UserBase) / space::PageSize)
    {
    }

    VirtualMemory::~VirtualMemory()
    {
        for (const auto& [base, region] : regions)
        {
            if (region.Type != memory::Image)
            {
                static_cast<void>(machine.ReleaseMemory(base));
            }
        }
    }

    void VirtualMemory::AddImage(bjit::guest::Address base, std::uint32_t size)
    {
        const bjit::guest::Address start = space::AlignDown(base, space::PageSize);
        const std::uint32_t pages = space::PagesFor(std::uint64_t(base) + size - start);
        std::scoped_lock lock(mutex);
        space.AllocateAt(start, pages);
        regions.emplace(start, Region{ memory::ExecuteReadWrite, memory::Image, std::vector<std::uint32_t>(pages, memory::ExecuteReadWrite) });
        // The image's memory is the console's too.
        static_cast<void>(physical.Charge(pages));
    }

    VirtualMemory::RegionMap::iterator VirtualMemory::RegionContaining(bjit::guest::Address address)
    {
        auto it = regions.upper_bound(address);
        if (it == regions.begin())
        {
            return regions.end();
        }
        --it;
        return address - it->first < it->second.Pages.size() * space::PageSize ? it : regions.end();
    }

    VirtualMemory::RegionMap::const_iterator VirtualMemory::RegionContaining(bjit::guest::Address address) const
    {
        return const_cast<VirtualMemory*>(this)->RegionContaining(address);
    }

    std::uint32_t VirtualMemory::Reserve(bjit::guest::Address& base, std::uint32_t pages, bool topDown, std::uint32_t protect)
    {
        if (base != 0)
        {
            const bjit::guest::Address start = space::AlignDown(base, space::AllocationGranularity);
            if (!space.AllocateAt(start, pages))
            {
                return status::ConflictingAddresses;
            }
            if (!machine.ReserveMemoryAt(start, pages * space::PageSize))
            {
                space.Free(start, pages);
                return status::ConflictingAddresses;
            }
            base = start;
        }
        else
        {
            for (;;)
            {
                const auto candidate = space.Allocate(pages, space::AllocationGranularity, UserRange, topDown);
                if (!candidate)
                {
                    return status::NoMemory;
                }
                auto reserved = machine.ReserveMemoryAt(*candidate, pages * space::PageSize);
                if (reserved)
                {
                    base = *candidate;
                    break;
                }
                if (reserved.error().Code != bjit::ErrorCode::AddressInUse)
                {
                    space.Free(*candidate, pages);
                    return status::NoMemory;
                }
                // Something outside the kernel maps these addresses; they stay taken.
            }
        }
        regions.emplace(base, Region{ protect, memory::Private, std::vector<std::uint32_t>(pages, 0) });
        return status::Success;
    }

    std::uint32_t VirtualMemory::Commit(bjit::guest::Address regionBase, Region& region, std::uint32_t firstPage, std::uint32_t count, std::uint32_t protect)
    {
        const auto first = region.Pages.begin() + firstPage;
        const auto newPages = static_cast<std::uint32_t>(std::count(first, first + count, 0u));
        if (!physical.Charge(newPages))
        {
            return status::NoMemory;
        }
        // Committing committed pages keeps their contents, so the range commits in one call.
        if (!machine.CommitMemory(regionBase + firstPage * space::PageSize, count * space::PageSize))
        {
            physical.Release(newPages);
            return status::NoMemory;
        }
        std::fill(first, first + count, protect);
        return status::Success;
    }

    void VirtualMemory::Decommit(bjit::guest::Address regionBase, Region& region, std::uint32_t firstPage, std::uint32_t count)
    {
        const auto first = region.Pages.begin() + firstPage;
        const auto committed = static_cast<std::uint32_t>(count - std::count(first, first + count, 0u));
        static_cast<void>(machine.DecommitMemory(regionBase + firstPage * space::PageSize, count * space::PageSize));
        std::fill(first, first + count, 0u);
        physical.Release(committed);
    }

    std::uint32_t VirtualMemory::Allocate(bjit::guest::Address& base, std::uint32_t& size, std::uint32_t type, std::uint32_t protect)
    {
        const bool reserving = (type & memory::Reserve) != 0;
        const bool committing = (type & memory::Commit) != 0;
        if (type & memory::Reset)
        {
            // The contents may be discarded; keeping them is allowed.
            return (reserving || committing) ? status::InvalidParameter : status::Success;
        }
        if (!(reserving || committing) || (type & ~(memory::Commit | memory::Reserve | memory::TopDown | memory::NoZero)) != 0 || size == 0)
        {
            return status::InvalidParameter;
        }
        if (!memory::IsValidProtect(protect))
        {
            return status::InvalidPageProtection;
        }
        if (base != 0 && (base < space::UserBase || std::uint64_t(base) + size > space::UserEnd))
        {
            return status::InvalidParameter;
        }

        std::scoped_lock lock(mutex);
        if (reserving)
        {
            const bjit::guest::Address start = base == 0 ? 0 : space::AlignDown(base, space::AllocationGranularity);
            const std::uint32_t pages = space::PagesFor(base == 0 ? size : std::uint64_t(base) + size - start);
            bjit::guest::Address reserved = start;
            if (const std::uint32_t result = Reserve(reserved, pages, (type & memory::TopDown) != 0, protect); result != status::Success)
            {
                return result;
            }
            if (committing)
            {
                Region& region = regions.at(reserved);
                if (const std::uint32_t result = Commit(reserved, region, 0, pages, protect); result != status::Success)
                {
                    static_cast<void>(machine.ReleaseMemory(reserved));
                    space.Free(reserved, pages);
                    regions.erase(reserved);
                    return result;
                }
            }
            base = reserved;
            size = pages * space::PageSize;
            return status::Success;
        }

        const bjit::guest::Address start = space::AlignDown(base, space::PageSize);
        const std::uint64_t end = space::AlignUp(std::uint64_t(base) + size, space::PageSize);
        const auto region = RegionContaining(start);
        if (region == regions.end() || region->second.Type == memory::Image)
        {
            return status::ConflictingAddresses;
        }
        const std::uint32_t firstPage = (start - region->first) / space::PageSize;
        const auto count = static_cast<std::uint32_t>((end - start) / space::PageSize);
        if (firstPage + count > region->second.Pages.size())
        {
            return status::ConflictingAddresses;
        }
        if (const std::uint32_t result = Commit(region->first, region->second, firstPage, count, protect); result != status::Success)
        {
            return result;
        }
        base = start;
        size = count * space::PageSize;
        return status::Success;
    }

    std::uint32_t VirtualMemory::Free(bjit::guest::Address& base, std::uint32_t& size, std::uint32_t type)
    {
        if (type != memory::Decommit && type != memory::Release)
        {
            return status::InvalidParameter;
        }
        std::scoped_lock lock(mutex);
        const auto region = RegionContaining(base);
        if (region == regions.end() || region->second.Type == memory::Image)
        {
            return status::MemoryNotAllocated;
        }
        const auto regionPages = static_cast<std::uint32_t>(region->second.Pages.size());
        if (type == memory::Release)
        {
            if (base != region->first)
            {
                return status::FreeVMNotAtBase;
            }
            if (size != 0 && space::PagesFor(size) != regionPages)
            {
                return status::UnableToFreeVM;
            }
            const auto committed = static_cast<std::uint32_t>(regionPages - std::count(region->second.Pages.begin(), region->second.Pages.end(), 0u));
            static_cast<void>(machine.ReleaseMemory(region->first));
            space.Free(region->first, regionPages);
            physical.Release(committed);
            regions.erase(region);
            size = regionPages * space::PageSize;
            return status::Success;
        }

        const bjit::guest::Address start = space::AlignDown(base, space::PageSize);
        const std::uint32_t firstPage = (start - region->first) / space::PageSize;
        const std::uint32_t count = size == 0 ? regionPages - firstPage : static_cast<std::uint32_t>((space::AlignUp(std::uint64_t(base) + size, space::PageSize) - start) / space::PageSize);
        if (firstPage + count > regionPages)
        {
            return status::UnableToFreeVM;
        }
        Decommit(region->first, region->second, firstPage, count);
        base = start;
        size = count * space::PageSize;
        return status::Success;
    }

    std::uint32_t VirtualMemory::Query(bjit::guest::Address address, MemoryInformation& information) const
    {
        if (address >= space::UserEnd)
        {
            return status::InvalidParameter;
        }
        const bjit::guest::Address page = space::AlignDown(address, space::PageSize);
        std::scoped_lock lock(mutex);
        const auto region = RegionContaining(page);
        if (region == regions.end())
        {
            const auto next = regions.upper_bound(page);
            const bjit::guest::Address end = next == regions.end() ? space::UserEnd : next->first;
            information = MemoryInformation{ page, 0, 0, end - page, memory::Free, memory::NoAccess, 0 };
            return status::Success;
        }
        const Region& found = region->second;
        const std::size_t first = (page - region->first) / space::PageSize;
        const std::uint32_t protect = found.Pages[first];
        std::size_t last = first + 1;
        while (last < found.Pages.size() && found.Pages[last] == protect)
        {
            last++;
        }
        information = MemoryInformation{
            .BaseAddress = page,
            .AllocationBase = region->first,
            .AllocationProtect = found.AllocationProtect,
            .RegionSize = static_cast<std::uint32_t>((last - first) * space::PageSize),
            .State = protect != 0 ? memory::Commit : memory::Reserve,
            .Protect = protect,
            .Type = found.Type,
        };
        return status::Success;
    }

    bool VirtualMemory::AllocationSize(bjit::guest::Address base, std::uint32_t& size) const
    {
        std::scoped_lock lock(mutex);
        const auto region = regions.find(base);
        if (region == regions.end())
        {
            return false;
        }
        size = static_cast<std::uint32_t>(region->second.Pages.size() * space::PageSize);
        return true;
    }

    bool VirtualMemory::ProtectAt(bjit::guest::Address address, std::uint32_t& protect) const
    {
        std::scoped_lock lock(mutex);
        const auto region = RegionContaining(address);
        if (region == regions.end())
        {
            return false;
        }
        protect = region->second.Pages[(address - region->first) / space::PageSize];
        return true;
    }

    bool VirtualMemory::SetProtect(bjit::guest::Address address, std::uint32_t size, std::uint32_t protect)
    {
        std::scoped_lock lock(mutex);
        const auto region = RegionContaining(address);
        if (region == regions.end())
        {
            return false;
        }
        const std::size_t first = (address - region->first) / space::PageSize;
        const std::size_t last = std::min<std::size_t>(region->second.Pages.size(), space::PagesFor(std::uint64_t(address) + size - region->first));
        for (std::size_t i = first; i < last; i++)
        {
            // Protection applies to committed pages only.
            if (region->second.Pages[i] != 0)
            {
                region->second.Pages[i] = protect;
            }
        }
        return true;
    }
}
