#pragma once

#include "memory/MemoryRegion.hpp"

#include <array>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace bkrnl
{
    // The kernel pool (ExAllocatePoolWithTag), in title memory. Small blocks come from pages
    // split into one size class each, kept on per-class free lists, so allocating and freeing
    // are constant time; the page records the class, so blocks carry no header the title
    // could overwrite. Large blocks take whole pages. Thread-safe.
    class Pool
    {
    public:
        explicit Pool(MemoryRegion& region) noexcept :
            m_Region(region)
        {
        }

        // Returns 0 when memory is exhausted.
        bjit::guest::Address allocate(std::uint32_t size);
        // Returns false when address is not a block allocate returned.
        bool free(bjit::guest::Address address);
        // The usable size of a block, or 0.
        std::uint32_t blockSize(bjit::guest::Address address) const;

    private:
        static constexpr std::uint32_t s_Granularity = 16;
        static constexpr std::uint32_t s_LargestSmall = 2048;
        static constexpr std::size_t s_ClassCount = s_LargestSmall / s_Granularity;

        MemoryRegion& m_Region;
        mutable std::mutex m_Mutex;
        std::array<std::vector<bjit::guest::Address>, s_ClassCount> m_FreeBlocks;
        // The size class of each page of small blocks.
        std::unordered_map<bjit::guest::Address, std::uint16_t> m_PageClass;
        // The page count of each large block.
        std::unordered_map<bjit::guest::Address, std::uint32_t> m_LargeBlocks;
    };
}
