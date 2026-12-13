#pragma once

#include "memory/MemoryRegion.hpp"

#include <array>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace bkrnl
{
    /// The kernel pool (ExAllocatePoolWithTag), in title memory.
    ///
    /// Small blocks come from pages split into one size class each, kept on per-class free
    /// lists, so allocating and freeing are constant time; the page records the class, so
    /// blocks carry no header the title could overwrite. Large blocks take whole pages.
    ///
    /// @note Thread-safe.
    class Pool
    {
    public:
        /// Makes an empty pool.
        ///
        /// @param sourceRegion The region its pages come from, which must outlive the pool.
        explicit Pool(MemoryRegion& sourceRegion) noexcept :
            region(sourceRegion)
        {
        }

        /// Allocates a block.
        ///
        /// @param size The bytes wanted; blocks above LargestSmall take whole pages, smaller
        ///        ones are rounded up to Granularity. 0 gives a block of Granularity bytes.
        /// @return The block's address, or 0 when the region is exhausted.
        bjit::guest::Address Allocate(std::uint32_t size);
        /// Frees a block.
        ///
        /// @param address The block's address.
        /// @return False, with nothing freed, when @p address is not a block Allocate returned.
        bool Free(bjit::guest::Address address);
        /// Finds a block's usable size.
        ///
        /// @param address The block's address.
        /// @return The bytes it holds, its size class or its pages, or 0 when @p address is in
        ///         no page of the pool.
        std::uint32_t BlockSize(bjit::guest::Address address) const;

    private:
        static constexpr std::uint32_t Granularity = 16;                      ///< The step between size classes.
        static constexpr std::uint32_t LargestSmall = 2048;                   ///< The largest small block.
        static constexpr std::size_t ClassCount = LargestSmall / Granularity; ///< The size classes.

        MemoryRegion& region;     ///< Where the pool's pages come from.
        mutable std::mutex mutex; ///< Guards the free lists and the maps.
        /// The free blocks of each size class; class c holds blocks of (c + 1) * Granularity bytes.
        std::array<std::vector<bjit::guest::Address>, ClassCount> freeBlocks;
        /// The size class of each page of small blocks.
        std::unordered_map<bjit::guest::Address, std::uint16_t> pageClass;
        /// The page count of each large block.
        std::unordered_map<bjit::guest::Address, std::uint32_t> largeBlocks;
    };
}
