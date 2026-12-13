#include "memory/MemoryRegion.hpp"

#include "memory/AddressSpace.hpp"

namespace bkrnl
{
    MemoryRegion::MemoryRegion(bjit::guest::Machine& guestMachine, PhysicalMemory& physicalMemory, bjit::guest::Address regionBase, std::uint32_t regionSize, bjit::guest::Address mirrorBase) noexcept :
        machine(guestMachine),
        physical(physicalMemory),
        base(regionBase),
        size(regionSize),
        mirror(mirrorBase),
        pages(regionBase, regionSize / space::PageSize)
    {
    }

    MemoryRegion::~MemoryRegion()
    {
        if (reserved)
        {
            static_cast<void>(machine.ReleaseMemory(base));
        }
    }

    bjit::Result<void> MemoryRegion::Reserve()
    {
        if (mirror)
        {
            if (machine.ReserveMirroredMemoryAt(base, mirror, size))
            {
                reserved = mirrored = true;
                return {};
            }
        }
        auto reservation = machine.ReserveMemoryAt(base, size);
        if (!reservation)
        {
            return std::unexpected(std::move(reservation.error()));
        }
        reserved = true;
        return {};
    }

    std::optional<bjit::guest::Address> MemoryRegion::Allocate(std::uint32_t pageCount, std::uint32_t alignment, PageRange bounds)
    {
        if (!physical.Charge(pageCount))
        {
            return std::nullopt;
        }
        std::optional<bjit::guest::Address> address;
        {
            std::scoped_lock lock(mutex);
            address = pages.Allocate(pageCount, alignment, bounds);
        }
        // Committing is a system call, kept outside the lock.
        if (!address || !machine.CommitMemory(*address, pageCount * space::PageSize))
        {
            if (address)
            {
                std::scoped_lock lock(mutex);
                pages.Free(*address, pageCount);
            }
            physical.Release(pageCount);
            return std::nullopt;
        }
        return address;
    }

    void MemoryRegion::Free(bjit::guest::Address address, std::uint32_t pageCount)
    {
        // Decommitting discards the contents, so the next allocation starts zeroed.
        static_cast<void>(machine.DecommitMemory(address, pageCount * space::PageSize));
        {
            std::scoped_lock lock(mutex);
            pages.Free(address, pageCount);
        }
        physical.Release(pageCount);
    }
}
