#include "memory/MemoryRegion.hpp"

#include "memory/AddressSpace.hpp"

namespace bkrnl
{
    MemoryRegion::MemoryRegion(bjit::guest::Machine& recompiler, PhysicalMemory& physical, bjit::guest::Address base, std::uint32_t size, bjit::guest::Address mirror) noexcept :
        m_Recompiler(recompiler),
        m_Physical(physical),
        m_Base(base),
        m_Size(size),
        m_Mirror(mirror),
        m_Pages(base, size / space::PageSize)
    {
    }

    MemoryRegion::~MemoryRegion()
    {
        if (m_Reserved)
        {
            static_cast<void>(m_Recompiler.ReleaseMemory(m_Base));
        }
    }

    bjit::Result<void> MemoryRegion::reserve()
    {
        if (m_Mirror)
        {
            if (m_Recompiler.ReserveMirroredMemoryAt(m_Base, m_Mirror, m_Size))
            {
                m_Reserved = m_Mirrored = true;
                return {};
            }
        }
        auto reserved = m_Recompiler.ReserveMemoryAt(m_Base, m_Size);
        if (!reserved)
        {
            return std::unexpected(std::move(reserved.error()));
        }
        m_Reserved = true;
        return {};
    }

    std::optional<bjit::guest::Address> MemoryRegion::allocate(std::uint32_t pages, std::uint32_t alignment, PageRange bounds)
    {
        if (!m_Physical.charge(pages))
        {
            return std::nullopt;
        }
        std::optional<bjit::guest::Address> address;
        {
            std::scoped_lock lock(m_Mutex);
            address = m_Pages.allocate(pages, alignment, bounds);
        }
        // Committing is a system call, kept outside the lock.
        if (!address || !m_Recompiler.CommitMemory(*address, pages * space::PageSize))
        {
            if (address)
            {
                std::scoped_lock lock(m_Mutex);
                m_Pages.free(*address, pages);
            }
            m_Physical.release(pages);
            return std::nullopt;
        }
        return address;
    }

    void MemoryRegion::free(bjit::guest::Address address, std::uint32_t pages)
    {
        // Decommitting discards the contents, so the next allocation starts zeroed.
        static_cast<void>(m_Recompiler.DecommitMemory(address, pages * space::PageSize));
        {
            std::scoped_lock lock(m_Mutex);
            m_Pages.free(address, pages);
        }
        m_Physical.release(pages);
    }
}
