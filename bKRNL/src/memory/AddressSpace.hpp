#pragma once

#include <bjit/guest/Memory.hpp>

#include <cstdint>

/// The Xbox's address space, as titles see it: where each kind of memory lives, and the page
/// arithmetic over it.
namespace bkrnl::space
{
    using bjit::guest::Address;

    constexpr std::uint32_t PageSize = 0x1000; ///< The bytes of a page.
    /// The granularity at which NtAllocateVirtualMemory reserves.
    constexpr std::uint32_t AllocationGranularity = 0x10000;

    /// The start of the range titles allocate virtual memory in.
    constexpr Address UserBase = 0x00010000;
    /// The end, exclusive, of the range titles allocate virtual memory in.
    constexpr Address UserEnd = 0x7FFF0000;

    /// Physical memory, mapped one to one: the address of physical address p is
    /// PhysicalBase + p. Contiguous memory comes from here.
    constexpr Address PhysicalBase = 0x80000000;
    constexpr std::uint32_t PhysicalSize = 64u << 20; ///< The bytes of the physical window.
    /// Physical memory again, write-combined, as the kernel maps it for the GPU: the
    /// Direct3D library hands out WriteCombinedBase + p for locks that ask for it.
    constexpr Address WriteCombinedBase = 0xF0000000;
    /// The bytes at the start of physical memory that hold the kernel's own variables, such as
    /// its data exports.
    constexpr std::uint32_t KernelDataSize = 1u << 20;

    /// The start of the range kernel stacks and pool live in.
    constexpr Address SystemBase = 0xD0000000;
    constexpr std::uint32_t SystemSize = 256u << 20; ///< The bytes of the system range.

    /// Finds where the write-combined view shows an address of the physical window.
    ///
    /// @param physicalWindow An address in the physical window, from PhysicalBase on.
    /// @return The same physical memory's address in the write-combined view.
    constexpr Address WriteCombined(Address physicalWindow) noexcept
    {
        return physicalWindow - PhysicalBase + WriteCombinedBase;
    }

    /// Counts the pages that hold a number of bytes.
    ///
    /// @param bytes The bytes.
    /// @return The pages, rounded up.
    constexpr std::uint32_t PagesFor(std::uint64_t bytes) noexcept
    {
        return static_cast<std::uint32_t>((bytes + PageSize - 1) / PageSize);
    }

    /// Rounds a value up to a multiple of an alignment.
    ///
    /// @param value The value.
    /// @param alignment The alignment, which must not be 0; any value, not only powers of two.
    /// @return The least multiple of @p alignment not below @p value.
    constexpr std::uint64_t AlignUp(std::uint64_t value, std::uint64_t alignment) noexcept
    {
        return (value + alignment - 1) / alignment * alignment;
    }

    /// Rounds an address down to a multiple of an alignment.
    ///
    /// @param value The address.
    /// @param alignment The alignment, which must not be 0.
    /// @return The greatest multiple of @p alignment not above @p value.
    constexpr Address AlignDown(Address value, std::uint32_t alignment) noexcept
    {
        return value / alignment * alignment;
    }
}
