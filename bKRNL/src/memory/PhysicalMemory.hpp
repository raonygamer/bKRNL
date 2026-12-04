#pragma once

#include <atomic>
#include <cstdint>

namespace bkrnl
{
    // The console's RAM, as a budget of pages. Every committed page of title-visible memory,
    // whatever its address, is charged to it, so that titles see the free memory an Xbox
    // would report and allocations fail where they would on one. Lock-free.
    class PhysicalMemory
    {
    public:
        explicit PhysicalMemory(std::uint32_t totalPages) noexcept :
            m_TotalPages(totalPages),
            m_AvailablePages(totalPages)
        {
        }

        // Charges pages; false, with nothing charged, when not enough are left.
        bool charge(std::uint32_t pages) noexcept
        {
            std::uint32_t available = m_AvailablePages.load(std::memory_order_relaxed);
            do
            {
                if (available < pages)
                {
                    return false;
                }
            }
            while (!m_AvailablePages.compare_exchange_weak(available, available - pages, std::memory_order_relaxed));
            return true;
        }

        void release(std::uint32_t pages) noexcept
        {
            m_AvailablePages.fetch_add(pages, std::memory_order_relaxed);
        }

        std::uint32_t totalPages() const noexcept
        {
            return m_TotalPages;
        }

        std::uint32_t availablePages() const noexcept
        {
            return m_AvailablePages.load(std::memory_order_relaxed);
        }

    private:
        std::uint32_t m_TotalPages;
        std::atomic<std::uint32_t> m_AvailablePages;
    };
}
