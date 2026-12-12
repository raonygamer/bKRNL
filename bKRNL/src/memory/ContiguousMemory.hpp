#pragma once

#include "memory/MemoryRegion.hpp"

#include <cstdint>
#include <map>
#include <mutex>

namespace bkrnl
{
    // Physically contiguous memory (MmAllocateContiguousMemory), from the window that maps
    // physical memory one to one. Thread-safe.
    class ContiguousMemory
    {
    public:
        explicit ContiguousMemory(MemoryRegion& region) noexcept :
            m_Region(region)
        {
        }

        // Physical bounds are inclusive. Returns 0 when nothing fits.
        bjit::guest::Address allocate(std::uint32_t size, std::uint32_t lowestPhysical, std::uint32_t highestPhysical, std::uint32_t alignment, std::uint32_t protect);
        bool free(bjit::guest::Address address);

        // Size and protection of the allocation that starts at address; false when none does.
        bool query(bjit::guest::Address address, std::uint32_t& size, std::uint32_t& protect) const;
        // Records new protection for the allocation containing address.
        bool setProtect(bjit::guest::Address address, std::uint32_t protect);
        std::uint32_t protectAt(bjit::guest::Address address) const;

        bool contains(bjit::guest::Address address) const noexcept
        {
            return m_Region.contains(address);
        }

    private:
        struct Allocation
        {
            std::uint32_t Pages;
            std::uint32_t Protect;
        };

        MemoryRegion& m_Region;
        mutable std::mutex m_Mutex;
        // Ordered, so that the allocation containing an address is found in logarithmic time.
        std::map<bjit::guest::Address, Allocation> m_Allocations;

        Allocation* containing(bjit::guest::Address address);
        const Allocation* containing(bjit::guest::Address address) const;
    };
}
