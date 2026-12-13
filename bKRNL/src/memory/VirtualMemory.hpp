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
        bool IsValidProtect(std::uint32_t protect) noexcept;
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

    /// The title's virtual address space (NtAllocateVirtualMemory and relatives).
    ///
    /// Regions are reserved at 64 KB granularity, with pages committed and protected
    /// individually, and committed pages charged to physical memory.
    ///
    /// @note Thread-safe.
    class VirtualMemory
    {
    public:
        /// Makes an empty address space over the user range, space::UserBase to space::UserEnd.
        ///
        /// @param guestMachine The machine whose memory it reserves, which must outlive it.
        /// @param physicalMemory The budget committed pages are charged to, which must outlive it.
        VirtualMemory(bjit::guest::Machine& guestMachine, PhysicalMemory& physicalMemory);
        VirtualMemory(const VirtualMemory&) = delete;
        VirtualMemory& operator=(const VirtualMemory&) = delete;
        /// Releases every region but the image's, which the machine owns.
        ~VirtualMemory();

        /// Records the title's image, which the machine mapped, as an image region of
        /// committed ExecuteReadWrite pages, and charges its pages to physical memory.
        ///
        /// @param base The image's first address.
        /// @param size Its bytes.
        void AddImage(bjit::guest::Address base, std::uint32_t size);

        /// Reserves, commits, or reserves and commits pages, as NtAllocateVirtualMemory does.
        ///
        /// @param base The address wanted, or 0 for any; receives the region's or the
        ///        committed run's first page.
        /// @param size The bytes wanted; receives the bytes reserved or committed, whole pages.
        /// @param type memory::Reserve, memory::Commit or both, optionally with
        ///        memory::TopDown or memory::NoZero; memory::Reset alone succeeds and keeps the
        ///        contents.
        /// @param protect The pages' protection.
        /// @return The NTSTATUS: InvalidParameter for a bad @p type, a 0 @p size or a range
        ///         outside the user range; InvalidPageProtection for a bad @p protect;
        ///         ConflictingAddresses when the addresses are taken, or when committing outside
        ///         one reserved region or in the image; NoMemory when the space or physical
        ///         memory is exhausted.
        std::uint32_t Allocate(bjit::guest::Address& base, std::uint32_t& size, std::uint32_t type, std::uint32_t protect);
        /// Decommits pages or releases a region, as NtFreeVirtualMemory does.
        ///
        /// @param base An address in the region; for memory::Release, its first page.
        ///        Receives the first page freed.
        /// @param size The bytes to decommit, 0 for the rest of the region; for
        ///        memory::Release, 0 or the region's size. Receives the bytes freed.
        /// @param type memory::Decommit or memory::Release.
        /// @return The NTSTATUS: InvalidParameter for another @p type; MemoryNotAllocated when
        ///         @p base lies in no region or in the image; FreeVMNotAtBase when releasing
        ///         from inside a region; UnableToFreeVM when the size does not fit the region.
        std::uint32_t Free(bjit::guest::Address& base, std::uint32_t& size, std::uint32_t type);
        /// Describes the run of pages at an address, as NtQueryVirtualMemory does.
        ///
        /// @param address The address.
        /// @param information Receives the run's description: the pages from @p address's
        ///        that share its state and protection, or the free pages up to the next region.
        /// @return The NTSTATUS: InvalidParameter when @p address is at or above
        ///         space::UserEnd.
        std::uint32_t Query(bjit::guest::Address address, MemoryInformation& information) const;

        /// Finds the size of the region that starts at an address, for the Mm queries.
        ///
        /// @param base The region's first page.
        /// @param size Receives the region's bytes.
        /// @return False, with nothing written, when no region starts at @p base.
        bool AllocationSize(bjit::guest::Address base, std::uint32_t& size) const;
        /// Finds the protection of the page at an address, for the Mm queries.
        ///
        /// @param address The address.
        /// @param protect Receives the page's protection, 0 when it is only reserved.
        /// @return False, with nothing written, when @p address lies in no region.
        bool ProtectAt(bjit::guest::Address address, std::uint32_t& protect) const;
        /// Records new protection for the committed pages of a range in one region.
        ///
        /// @param address The range's first address.
        /// @param size Its bytes; the range is cut at the region's end.
        /// @param protect The protection, not checked.
        /// @return False when @p address lies in no region.
        bool SetProtect(bjit::guest::Address address, std::uint32_t size, std::uint32_t protect);

    private:
        /// A reserved region.
        struct Region
        {
            std::uint32_t AllocationProtect; ///< The protection it was reserved with.
            std::uint32_t Type;              ///< memory::Private or memory::Image.
            /// Per page: its protection when committed, zero when only reserved.
            std::vector<std::uint32_t> Pages;
        };

        /// The regions by first page.
        using RegionMap = std::map<bjit::guest::Address, Region>;

        /// Finds the region containing an address; the caller holds the mutex.
        ///
        /// @param address The address.
        /// @return The region, or regions.end() when none contains @p address.
        RegionMap::iterator RegionContaining(bjit::guest::Address address);
        /// Finds the region containing an address; the caller holds the mutex.
        ///
        /// @param address The address.
        /// @return The region, or regions.end() when none contains @p address.
        RegionMap::const_iterator RegionContaining(bjit::guest::Address address) const;
        /// Reserves a region of uncommitted pages; the caller holds the mutex.
        ///
        /// @param base The address wanted, rounded down to the allocation granularity, or 0
        ///        for any; receives the region's first page.
        /// @param pages The region's pages.
        /// @param topDown Whether, with no address wanted, to take the highest free addresses.
        /// @param protect The protection to record as the region's AllocationProtect.
        /// @return The NTSTATUS: ConflictingAddresses when the addresses wanted are taken,
        ///         NoMemory when no free addresses can be reserved.
        std::uint32_t Reserve(bjit::guest::Address& base, std::uint32_t pages, bool topDown, std::uint32_t protect);
        /// Commits pages of a region, charging those not yet committed; the caller holds the mutex.
        ///
        /// @param regionBase The region's first page.
        /// @param region The region.
        /// @param firstPage The index of the first page to commit.
        /// @param count The pages to commit.
        /// @param protect Their protection.
        /// @return The NTSTATUS: NoMemory, with nothing committed, when physical memory is
        ///         exhausted or the machine cannot commit.
        std::uint32_t Commit(bjit::guest::Address regionBase, Region& region, std::uint32_t firstPage, std::uint32_t count, std::uint32_t protect);
        /// Decommits pages of a region and releases the charge of those committed; the caller
        /// holds the mutex.
        ///
        /// @param regionBase The region's first page.
        /// @param region The region.
        /// @param firstPage The index of the first page to decommit.
        /// @param count The pages to decommit.
        void Decommit(bjit::guest::Address regionBase, Region& region, std::uint32_t firstPage, std::uint32_t count);

        bjit::guest::Machine& machine; ///< The machine whose memory the regions are.
        PhysicalMemory& physical;      ///< The budget committed pages are charged to.
        mutable std::mutex mutex;      ///< Guards space and regions.
        PageAllocator space;           ///< Which pages of the user range regions take.
        RegionMap regions;             ///< The regions, the image's included.
    };
}
