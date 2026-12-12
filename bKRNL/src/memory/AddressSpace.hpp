#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstdint>

// The Xbox's address space, as titles see it.
namespace bkrnl::space
{
    using bjit::guest::Address;

    constexpr std::uint32_t PageSize = 0x1000;
    // NtAllocateVirtualMemory reserves at this granularity.
    constexpr std::uint32_t AllocationGranularity = 0x10000;

    // Titles allocate virtual memory here.
    constexpr Address UserBase = 0x00010000;
    constexpr Address UserEnd = 0x7FFF0000;

    // Physical memory, mapped one to one: the address of physical address p is
    // PhysicalBase + p. Contiguous memory comes from here.
    constexpr Address PhysicalBase = 0x80000000;
    constexpr std::uint32_t PhysicalSize = 64u << 20;
    // Physical memory again, write-combined, as the kernel maps it for the GPU: the
    // Direct3D library hands out WriteCombinedBase + p for locks that ask for it.
    constexpr Address WriteCombinedBase = 0xF0000000;
    // The first megabyte holds the kernel's own variables, such as its data exports.
    constexpr std::uint32_t KernelDataSize = 1u << 20;

    // Kernel stacks and pool.
    constexpr Address SystemBase = 0xD0000000;
    constexpr std::uint32_t SystemSize = 256u << 20;

    // Where the write-combined view shows the physical window's address.
    constexpr Address writeCombined(Address physicalWindow) noexcept
    {
        return physicalWindow - PhysicalBase + WriteCombinedBase;
    }

    constexpr std::uint32_t pagesFor(std::uint64_t bytes) noexcept
    {
        return static_cast<std::uint32_t>((bytes + PageSize - 1) / PageSize);
    }

    constexpr std::uint64_t alignUp(std::uint64_t value, std::uint64_t alignment) noexcept
    {
        return (value + alignment - 1) / alignment * alignment;
    }

    constexpr Address alignDown(Address value, std::uint32_t alignment) noexcept
    {
        return value / alignment * alignment;
    }
}
