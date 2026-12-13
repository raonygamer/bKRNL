#pragma once

#include "memory/MemoryRegion.hpp"

#include <cstdint>
#include <map>
#include <mutex>

namespace bkrnl
{
    /// Physically contiguous memory (MmAllocateContiguousMemory), from the window that maps
    /// physical memory one to one.
    ///
    /// @note Thread-safe.
    class ContiguousMemory
    {
    public:
        /// Makes an allocator with nothing allocated.
        ///
        /// @param physicalWindow The region that maps physical memory one to one, which must
        ///        outlive the allocator.
        explicit ContiguousMemory(MemoryRegion& physicalWindow) noexcept :
            region(physicalWindow)
        {
        }

        /// Allocates physically contiguous pages.
        ///
        /// @param size The bytes wanted, rounded up to pages.
        /// @param lowestPhysical The lowest physical address the allocation may start at.
        /// @param highestPhysical The highest physical address it may reach, inclusive;
        ///        clamped to physical memory.
        /// @param alignment Its alignment in bytes; below a page means a page.
        /// @param protect The page protection to record for it, as the title gave it.
        /// @return Its address in the physical window, or 0 when @p size is 0, the bounds are
        ///         empty or outside physical memory, or nothing fits.
        bjit::guest::Address Allocate(std::uint32_t size, std::uint32_t lowestPhysical, std::uint32_t highestPhysical, std::uint32_t alignment, std::uint32_t protect);
        /// Frees an allocation.
        ///
        /// @param address The address Allocate returned.
        /// @return False, with nothing freed, when no allocation starts at @p address.
        bool Free(bjit::guest::Address address);

        /// Finds the size and protection of the allocation that starts at an address.
        ///
        /// @param address The allocation's address.
        /// @param size Receives its bytes, whole pages.
        /// @param protect Receives its recorded protection.
        /// @return False, with neither written, when no allocation starts at @p address.
        bool Query(bjit::guest::Address address, std::uint32_t& size, std::uint32_t& protect) const;
        /// Records new protection for the allocation containing an address.
        ///
        /// @param address Any address in the allocation.
        /// @param protect The protection.
        /// @return False when no allocation contains @p address.
        bool SetProtect(bjit::guest::Address address, std::uint32_t protect);
        /// Finds the protection recorded for the allocation containing an address.
        ///
        /// @param address Any address in the allocation.
        /// @return The protection, or 0 when no allocation contains @p address.
        std::uint32_t ProtectAt(bjit::guest::Address address) const;

        /// @param address A title address.
        /// @return Whether @p address lies in the physical window.
        bool Contains(bjit::guest::Address address) const noexcept
        {
            return region.Contains(address);
        }

    private:
        /// What the allocator keeps of each allocation.
        struct Allocation
        {
            std::uint32_t Pages;   ///< Its pages.
            std::uint32_t Protect; ///< The protection recorded for it.
        };

        MemoryRegion& region;     ///< The physical window.
        mutable std::mutex mutex; ///< Guards allocations.
        /// The allocations by address, ordered, so that the allocation containing an address is
        /// found in logarithmic time.
        std::map<bjit::guest::Address, Allocation> allocations;

        /// Finds the allocation containing an address; the caller holds the mutex.
        ///
        /// @param address The address.
        /// @return The allocation, or null when none contains @p address.
        Allocation* Containing(bjit::guest::Address address);
        /// Finds the allocation containing an address; the caller holds the mutex.
        ///
        /// @param address The address.
        /// @return The allocation, or null when none contains @p address.
        const Allocation* Containing(bjit::guest::Address address) const;
    };
}
