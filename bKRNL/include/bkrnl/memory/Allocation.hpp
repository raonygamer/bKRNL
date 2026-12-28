#pragma once

#include <bkrnl/Export.hpp>

#include <cstdint>

namespace bkrnl
{
    /// The values of the virtual memory exports: the MEM_ allocation types and states and the
    /// PAGE_ protections, as titles pass and read them.
    namespace memory
    {
        constexpr std::uint32_t Commit = 0x1000;    ///< MEM_COMMIT: commit pages; a committed page's state.
        constexpr std::uint32_t Reserve = 0x2000;   ///< MEM_RESERVE: reserve a region; a reserved page's state.
        constexpr std::uint32_t Decommit = 0x4000;  ///< MEM_DECOMMIT: decommit pages, keeping the region.
        constexpr std::uint32_t Release = 0x8000;   ///< MEM_RELEASE: release a whole region.
        constexpr std::uint32_t Free = 0x10000;     ///< MEM_FREE: the state of pages in no region.
        constexpr std::uint32_t Private = 0x20000;  ///< MEM_PRIVATE: the type of regions titles allocate.
        constexpr std::uint32_t Reset = 0x80000;    ///< MEM_RESET: the pages' contents may be discarded.
        constexpr std::uint32_t TopDown = 0x100000; ///< MEM_TOP_DOWN: reserve at the highest free addresses.
        constexpr std::uint32_t NoZero = 0x800000;  ///< MEM_NOZERO: the pages need not be zeroed.
        constexpr std::uint32_t Image = 0x1000000;  ///< MEM_IMAGE: the type of the title's image.

        constexpr std::uint32_t NoAccess = 0x01;         ///< PAGE_NOACCESS.
        constexpr std::uint32_t ReadWrite = 0x04;        ///< PAGE_READWRITE.
        constexpr std::uint32_t ExecuteReadWrite = 0x40; ///< PAGE_EXECUTE_READWRITE.

        /// Checks a page protection a title passes.
        ///
        /// @param protect The protection.
        /// @return Whether @p protect is one access value, optionally with GUARD, NOCACHE or
        ///         WRITECOMBINE.
        BKRNL_API bool IsValidProtect(std::uint32_t protect) noexcept;
    }

    /// What NtQueryVirtualMemory reports of a run of pages, laid out as MEMORY_BASIC_INFORMATION.
    struct MemoryInformation
    {
        bjit::guest::Address BaseAddress;    ///< The run's first page.
        bjit::guest::Address AllocationBase; ///< The region's first page, or 0 for free pages.
        std::uint32_t AllocationProtect;     ///< The protection the region was reserved with.
        std::uint32_t RegionSize;            ///< The run's bytes: the pages from BaseAddress that share its state and protection.
        std::uint32_t State;                 ///< memory::Commit, memory::Reserve or memory::Free.
        std::uint32_t Protect;               ///< The run's protection; 0 for reserved pages.
        std::uint32_t Type;                  ///< memory::Private or memory::Image, or 0 for free pages.
    };

    static_assert(sizeof(MemoryInformation) == 0x1C);
}
