#pragma once

#include <atomic>
#include <cstdint>

namespace bkrnl
{
    /// The console's RAM, as a budget of pages.
    ///
    /// Every committed page of title-visible memory, whatever its address, is charged to it, so
    /// that titles see the free memory an Xbox would report and allocations fail where they
    /// would on one.
    ///
    /// @note Lock-free: any thread may charge and release at once.
    class PhysicalMemory
    {
    public:
        /// Makes a budget with all its pages available.
        ///
        /// @param ramPages The pages of RAM the console has.
        explicit PhysicalMemory(std::uint32_t ramPages) noexcept :
            totalPages(ramPages),
            availablePages(ramPages)
        {
        }

        /// Charges pages to the budget.
        ///
        /// @param pages The pages to charge.
        /// @return True, or false with nothing charged when fewer than @p pages are left.
        bool Charge(std::uint32_t pages) noexcept
        {
            std::uint32_t available = availablePages.load(std::memory_order_relaxed);
            do
            {
                if (available < pages)
                {
                    return false;
                }
            }
            while (!availablePages.compare_exchange_weak(available, available - pages, std::memory_order_relaxed));
            return true;
        }

        /// Gives back pages a Charge took.
        ///
        /// @param pages The pages to give back.
        void Release(std::uint32_t pages) noexcept
        {
            availablePages.fetch_add(pages, std::memory_order_relaxed);
        }

        /// @return The pages of RAM the console has.
        std::uint32_t GetTotalPages() const noexcept
        {
            return totalPages;
        }

        /// @return The pages not charged.
        std::uint32_t GetAvailablePages() const noexcept
        {
            return availablePages.load(std::memory_order_relaxed);
        }

    private:
        std::uint32_t totalPages;                  ///< The pages of RAM the console has.
        std::atomic<std::uint32_t> availablePages; ///< The pages not charged.
    };
}
