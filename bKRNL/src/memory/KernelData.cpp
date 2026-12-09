#include "memory/KernelData.hpp"

#include "memory/AddressSpace.hpp"

#include <new>

namespace bkrnl
{
    namespace
    {
        // The first page stays unused: it holds the values unbound kernel thunks point at.
        constexpr std::uint32_t s_FirstOffset = space::PageSize;
    }

    KernelData::~KernelData()
    {
        if (m_Reserved)
        {
            static_cast<void>(m_Recompiler.releaseGuestMemory(space::PhysicalBase));
        }
    }

    bjit::Result<void> KernelData::reserve()
    {
        auto reserved = m_Recompiler.reserveMirroredGuestMemoryAt(space::PhysicalBase, space::WriteCombinedBase, space::KernelDataSize);
        m_Mirrored = reserved.has_value();
        if (!reserved)
        {
            reserved = m_Recompiler.reserveGuestMemoryAt(space::PhysicalBase, space::KernelDataSize);
        }
        if (!reserved)
        {
            return std::unexpected(std::move(reserved.error()));
        }
        m_Reserved = true;
        if (auto committed = m_Recompiler.commitGuestMemory(space::PhysicalBase + s_FirstOffset, space::KernelDataSize - s_FirstOffset); !committed)
        {
            return committed;
        }
        m_Next = space::PhysicalBase + s_FirstOffset;
        return {};
    }

    bjit::Address KernelData::allocate(std::uint32_t size, std::uint32_t alignment)
    {
        std::scoped_lock lock(m_Mutex);
        const auto address = static_cast<bjit::Address>(space::alignUp(m_Next, alignment));
        if (std::uint64_t(address) + size > space::PhysicalBase + space::KernelDataSize)
        {
            throw std::bad_alloc();
        }
        m_Next = address + size;
        return address;
    }
}
