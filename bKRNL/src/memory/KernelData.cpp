#include "memory/KernelData.hpp"

#include "memory/AddressSpace.hpp"

#include <new>

namespace bkrnl
{
    namespace
    {
        /// The offset of the first byte Allocate hands out. The first page stays unused: it
        /// holds the values unbound kernel thunks point at.
        constexpr std::uint32_t FirstOffset = space::PageSize;
    }

    KernelData::~KernelData()
    {
        if (reserved)
        {
            static_cast<void>(machine.ReleaseMemory(space::PhysicalBase));
        }
    }

    bjit::Result<void> KernelData::Reserve()
    {
        auto reservation = machine.ReserveMirroredMemoryAt(space::PhysicalBase, space::WriteCombinedBase, space::KernelDataSize);
        mirrored = reservation.has_value();
        if (!reservation)
        {
            reservation = machine.ReserveMemoryAt(space::PhysicalBase, space::KernelDataSize);
        }
        if (!reservation)
        {
            return std::unexpected(std::move(reservation.error()));
        }
        reserved = true;
        if (auto committed = machine.CommitMemory(space::PhysicalBase + FirstOffset, space::KernelDataSize - FirstOffset); !committed)
        {
            return committed;
        }
        next = space::PhysicalBase + FirstOffset;
        return {};
    }

    bjit::guest::Address KernelData::Allocate(std::uint32_t size, std::uint32_t alignment)
    {
        std::scoped_lock lock(mutex);
        const auto address = static_cast<bjit::guest::Address>(space::AlignUp(next, alignment));
        if (std::uint64_t(address) + size > space::PhysicalBase + space::KernelDataSize)
        {
            throw std::bad_alloc();
        }
        next = address + size;
        return address;
    }
}
