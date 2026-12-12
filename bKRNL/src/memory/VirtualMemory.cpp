#include "memory/VirtualMemory.hpp"

#include "Status.hpp"
#include "memory/AddressSpace.hpp"

#include <algorithm>

namespace bkrnl
{
    namespace
    {
        constexpr std::uint32_t s_GranularityPages = space::AllocationGranularity / space::PageSize;
        constexpr std::uint32_t s_ModifierMask = 0x100 | 0x200 | 0x400;
        constexpr PageRange s_UserRange{ space::UserBase, space::UserEnd - 1 };
    }

    bool memory::isValidProtect(std::uint32_t protect) noexcept
    {
        const std::uint32_t access = protect & ~s_ModifierMask;
        return access != 0 && (access & (access - 1)) == 0 && access <= 0x80;
    }

    VirtualMemory::VirtualMemory(bjit::guest::Machine& recompiler, PhysicalMemory& physical) :
        m_Recompiler(recompiler),
        m_Physical(physical),
        m_Space(space::UserBase, (space::UserEnd - space::UserBase) / space::PageSize)
    {
    }

    VirtualMemory::~VirtualMemory()
    {
        for (const auto& [base, region] : m_Regions)
        {
            if (region.Type != memory::Image)
            {
                static_cast<void>(m_Recompiler.ReleaseMemory(base));
            }
        }
    }

    void VirtualMemory::addImage(bjit::guest::Address base, std::uint32_t size)
    {
        const bjit::guest::Address start = space::alignDown(base, space::PageSize);
        const std::uint32_t pages = space::pagesFor(std::uint64_t(base) + size - start);
        std::scoped_lock lock(m_Mutex);
        m_Space.allocateAt(start, pages);
        m_Regions.emplace(start, Region{ memory::ExecuteReadWrite, memory::Image, std::vector<std::uint32_t>(pages, memory::ExecuteReadWrite) });
        // The image's memory is the console's too.
        static_cast<void>(m_Physical.charge(pages));
    }

    VirtualMemory::RegionMap::iterator VirtualMemory::regionContaining(bjit::guest::Address address)
    {
        auto it = m_Regions.upper_bound(address);
        if (it == m_Regions.begin())
        {
            return m_Regions.end();
        }
        --it;
        return address - it->first < it->second.Pages.size() * space::PageSize ? it : m_Regions.end();
    }

    VirtualMemory::RegionMap::const_iterator VirtualMemory::regionContaining(bjit::guest::Address address) const
    {
        return const_cast<VirtualMemory*>(this)->regionContaining(address);
    }

    std::uint32_t VirtualMemory::reserve(bjit::guest::Address& base, std::uint32_t pages, bool topDown, std::uint32_t protect)
    {
        if (base != 0)
        {
            const bjit::guest::Address start = space::alignDown(base, space::AllocationGranularity);
            if (!m_Space.allocateAt(start, pages))
            {
                return status::ConflictingAddresses;
            }
            if (!m_Recompiler.ReserveMemoryAt(start, pages * space::PageSize))
            {
                m_Space.free(start, pages);
                return status::ConflictingAddresses;
            }
            base = start;
        }
        else
        {
            for (;;)
            {
                const auto candidate = m_Space.allocate(pages, space::AllocationGranularity, s_UserRange, topDown);
                if (!candidate)
                {
                    return status::NoMemory;
                }
                auto reserved = m_Recompiler.ReserveMemoryAt(*candidate, pages * space::PageSize);
                if (reserved)
                {
                    base = *candidate;
                    break;
                }
                if (reserved.error().Code != bjit::ErrorCode::AddressInUse)
                {
                    m_Space.free(*candidate, pages);
                    return status::NoMemory;
                }
                // Something outside the kernel maps these addresses; they stay taken.
            }
        }
        m_Regions.emplace(base, Region{ protect, memory::Private, std::vector<std::uint32_t>(pages, 0) });
        return status::Success;
    }

    std::uint32_t VirtualMemory::commit(bjit::guest::Address regionBase, Region& region, std::uint32_t firstPage, std::uint32_t count, std::uint32_t protect)
    {
        const auto first = region.Pages.begin() + firstPage;
        const auto newPages = static_cast<std::uint32_t>(std::count(first, first + count, 0u));
        if (!m_Physical.charge(newPages))
        {
            return status::NoMemory;
        }
        // Committing committed pages keeps their contents, so the range commits in one call.
        if (!m_Recompiler.CommitMemory(regionBase + firstPage * space::PageSize, count * space::PageSize))
        {
            m_Physical.release(newPages);
            return status::NoMemory;
        }
        std::fill(first, first + count, protect);
        return status::Success;
    }

    void VirtualMemory::decommit(bjit::guest::Address regionBase, Region& region, std::uint32_t firstPage, std::uint32_t count)
    {
        const auto first = region.Pages.begin() + firstPage;
        const auto committed = static_cast<std::uint32_t>(count - std::count(first, first + count, 0u));
        static_cast<void>(m_Recompiler.DecommitMemory(regionBase + firstPage * space::PageSize, count * space::PageSize));
        std::fill(first, first + count, 0u);
        m_Physical.release(committed);
    }

    std::uint32_t VirtualMemory::allocate(bjit::guest::Address& base, std::uint32_t& size, std::uint32_t type, std::uint32_t protect)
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
        if (!memory::isValidProtect(protect))
        {
            return status::InvalidPageProtection;
        }
        if (base != 0 && (base < space::UserBase || std::uint64_t(base) + size > space::UserEnd))
        {
            return status::InvalidParameter;
        }

        std::scoped_lock lock(m_Mutex);
        if (reserving)
        {
            const bjit::guest::Address start = base == 0 ? 0 : space::alignDown(base, space::AllocationGranularity);
            const std::uint32_t pages = space::pagesFor(base == 0 ? size : std::uint64_t(base) + size - start);
            bjit::guest::Address reserved = start;
            if (const std::uint32_t result = reserve(reserved, pages, (type & memory::TopDown) != 0, protect); result != status::Success)
            {
                return result;
            }
            if (committing)
            {
                Region& region = m_Regions.at(reserved);
                if (const std::uint32_t result = commit(reserved, region, 0, pages, protect); result != status::Success)
                {
                    static_cast<void>(m_Recompiler.ReleaseMemory(reserved));
                    m_Space.free(reserved, pages);
                    m_Regions.erase(reserved);
                    return result;
                }
            }
            base = reserved;
            size = pages * space::PageSize;
            return status::Success;
        }

        const bjit::guest::Address start = space::alignDown(base, space::PageSize);
        const std::uint64_t end = space::alignUp(std::uint64_t(base) + size, space::PageSize);
        const auto region = regionContaining(start);
        if (region == m_Regions.end() || region->second.Type == memory::Image)
        {
            return status::ConflictingAddresses;
        }
        const std::uint32_t firstPage = (start - region->first) / space::PageSize;
        const auto count = static_cast<std::uint32_t>((end - start) / space::PageSize);
        if (firstPage + count > region->second.Pages.size())
        {
            return status::ConflictingAddresses;
        }
        if (const std::uint32_t result = commit(region->first, region->second, firstPage, count, protect); result != status::Success)
        {
            return result;
        }
        base = start;
        size = count * space::PageSize;
        return status::Success;
    }

    std::uint32_t VirtualMemory::free(bjit::guest::Address& base, std::uint32_t& size, std::uint32_t type)
    {
        if (type != memory::Decommit && type != memory::Release)
        {
            return status::InvalidParameter;
        }
        std::scoped_lock lock(m_Mutex);
        const auto region = regionContaining(base);
        if (region == m_Regions.end() || region->second.Type == memory::Image)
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
            if (size != 0 && space::pagesFor(size) != regionPages)
            {
                return status::UnableToFreeVM;
            }
            const auto committed = static_cast<std::uint32_t>(regionPages - std::count(region->second.Pages.begin(), region->second.Pages.end(), 0u));
            static_cast<void>(m_Recompiler.ReleaseMemory(region->first));
            m_Space.free(region->first, regionPages);
            m_Physical.release(committed);
            m_Regions.erase(region);
            size = regionPages * space::PageSize;
            return status::Success;
        }

        const bjit::guest::Address start = space::alignDown(base, space::PageSize);
        const std::uint32_t firstPage = (start - region->first) / space::PageSize;
        const std::uint32_t count = size == 0 ? regionPages - firstPage : static_cast<std::uint32_t>((space::alignUp(std::uint64_t(base) + size, space::PageSize) - start) / space::PageSize);
        if (firstPage + count > regionPages)
        {
            return status::UnableToFreeVM;
        }
        decommit(region->first, region->second, firstPage, count);
        base = start;
        size = count * space::PageSize;
        return status::Success;
    }

    std::uint32_t VirtualMemory::query(bjit::guest::Address address, MemoryInformation& information) const
    {
        if (address >= space::UserEnd)
        {
            return status::InvalidParameter;
        }
        const bjit::guest::Address page = space::alignDown(address, space::PageSize);
        std::scoped_lock lock(m_Mutex);
        const auto region = regionContaining(page);
        if (region == m_Regions.end())
        {
            const auto next = m_Regions.upper_bound(page);
            const bjit::guest::Address end = next == m_Regions.end() ? space::UserEnd : next->first;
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

    bool VirtualMemory::allocationSize(bjit::guest::Address base, std::uint32_t& size) const
    {
        std::scoped_lock lock(m_Mutex);
        const auto region = m_Regions.find(base);
        if (region == m_Regions.end())
        {
            return false;
        }
        size = static_cast<std::uint32_t>(region->second.Pages.size() * space::PageSize);
        return true;
    }

    bool VirtualMemory::protectAt(bjit::guest::Address address, std::uint32_t& protect) const
    {
        std::scoped_lock lock(m_Mutex);
        const auto region = regionContaining(address);
        if (region == m_Regions.end())
        {
            return false;
        }
        protect = region->second.Pages[(address - region->first) / space::PageSize];
        return true;
    }

    bool VirtualMemory::setProtect(bjit::guest::Address address, std::uint32_t size, std::uint32_t protect)
    {
        std::scoped_lock lock(m_Mutex);
        const auto region = regionContaining(address);
        if (region == m_Regions.end())
        {
            return false;
        }
        const std::size_t first = (address - region->first) / space::PageSize;
        const std::size_t last = std::min<std::size_t>(region->second.Pages.size(), space::pagesFor(std::uint64_t(address) + size - region->first));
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
