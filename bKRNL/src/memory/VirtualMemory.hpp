#pragma once

#include "memory/PageAllocator.hpp"
#include "memory/PhysicalMemory.hpp"

#include <bjit/guest/Machine.hpp>

#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

namespace bkrnl
{
    namespace memory
    {
        constexpr std::uint32_t Commit = 0x1000;
        constexpr std::uint32_t Reserve = 0x2000;
        constexpr std::uint32_t Decommit = 0x4000;
        constexpr std::uint32_t Release = 0x8000;
        constexpr std::uint32_t Free = 0x10000;
        constexpr std::uint32_t Private = 0x20000;
        constexpr std::uint32_t Reset = 0x80000;
        constexpr std::uint32_t TopDown = 0x100000;
        constexpr std::uint32_t NoZero = 0x800000;
        constexpr std::uint32_t Image = 0x1000000;

        constexpr std::uint32_t NoAccess = 0x01;
        constexpr std::uint32_t ReadWrite = 0x04;
        constexpr std::uint32_t ExecuteReadWrite = 0x40;

        // Whether protect is one access value, optionally with GUARD, NOCACHE or WRITECOMBINE.
        bool isValidProtect(std::uint32_t protect) noexcept;
    }

    // MEMORY_BASIC_INFORMATION.
    struct MemoryInformation
    {
        bjit::guest::Address BaseAddress;
        bjit::guest::Address AllocationBase;
        std::uint32_t AllocationProtect;
        std::uint32_t RegionSize;
        std::uint32_t State;
        std::uint32_t Protect;
        std::uint32_t Type;
    };

    static_assert(sizeof(MemoryInformation) == 0x1C);

    // The title's virtual address space (NtAllocateVirtualMemory and relatives): regions
    // reserved at 64 KB granularity, with pages committed and protected individually, and
    // committed pages charged to physical memory. Thread-safe.
    class VirtualMemory
    {
    public:
        VirtualMemory(bjit::guest::Machine& recompiler, PhysicalMemory& physical);
        VirtualMemory(const VirtualMemory&) = delete;
        VirtualMemory& operator=(const VirtualMemory&) = delete;
        ~VirtualMemory();

        // Records the title's image, which the recompiler mapped, as an image region.
        void addImage(bjit::guest::Address base, std::uint32_t size);

        // NTSTATUS results; base and size are updated as the exports report them.
        std::uint32_t allocate(bjit::guest::Address& base, std::uint32_t& size, std::uint32_t type, std::uint32_t protect);
        std::uint32_t free(bjit::guest::Address& base, std::uint32_t& size, std::uint32_t type);
        std::uint32_t query(bjit::guest::Address address, MemoryInformation& information) const;

        // For the Mm queries: whether address lies in a region, and its details.
        bool allocationSize(bjit::guest::Address base, std::uint32_t& size) const;
        bool protectAt(bjit::guest::Address address, std::uint32_t& protect) const;
        bool setProtect(bjit::guest::Address address, std::uint32_t size, std::uint32_t protect);

    private:
        struct Region
        {
            std::uint32_t AllocationProtect;
            std::uint32_t Type;
            // Per page: its protection when committed, zero when only reserved.
            std::vector<std::uint32_t> Pages;
        };

        using RegionMap = std::map<bjit::guest::Address, Region>;

        RegionMap::iterator regionContaining(bjit::guest::Address address);
        RegionMap::const_iterator regionContaining(bjit::guest::Address address) const;
        std::uint32_t reserve(bjit::guest::Address& base, std::uint32_t pages, bool topDown, std::uint32_t protect);
        std::uint32_t commit(bjit::guest::Address regionBase, Region& region, std::uint32_t firstPage, std::uint32_t count, std::uint32_t protect);
        void decommit(bjit::guest::Address regionBase, Region& region, std::uint32_t firstPage, std::uint32_t count);

        bjit::guest::Machine& m_Recompiler;
        PhysicalMemory& m_Physical;
        mutable std::mutex m_Mutex;
        PageAllocator m_Space;
        RegionMap m_Regions;
    };
}
