#include "memory/MemoryManager.hpp"

#include "Status.hpp"
#include "memory/AddressSpace.hpp"

namespace bkrnl
{
    namespace
    {
        /// The ordinals of the exports the memory manager binds, each named after its export.
        namespace ordinal
        {
            constexpr std::uint32_t ExAllocatePoolWithTag = 15;         ///< Allocates pool memory.
            constexpr std::uint32_t ExFreePool = 17;                    ///< Frees pool memory.
            constexpr std::uint32_t ExQueryPoolBlockSize = 23;          ///< Reports a pool block's size.
            constexpr std::uint32_t MmAllocateContiguousMemory = 165;   ///< Allocates physically contiguous memory.
            constexpr std::uint32_t MmAllocateContiguousMemoryEx = 166; ///< Allocates physically contiguous memory within bounds.
            constexpr std::uint32_t MmClaimGpuInstanceMemory = 168;     ///< Claims the GPU's instance memory.
            constexpr std::uint32_t MmFreeContiguousMemory = 171;       ///< Frees physically contiguous memory.
            constexpr std::uint32_t MmGetPhysicalAddress = 173;         ///< Translates an address to its physical address.
            constexpr std::uint32_t MmLockUnlockBufferPages = 175;      ///< Locks or unlocks a buffer's pages.
            constexpr std::uint32_t MmLockUnlockPhysicalPage = 176;     ///< Locks or unlocks a physical page.
            constexpr std::uint32_t MmPersistContiguousMemory = 178;    ///< Keeps contiguous memory across a reboot.
            constexpr std::uint32_t MmQueryAddressProtect = 179;        ///< Reports an address's page protection.
            constexpr std::uint32_t MmQueryAllocationSize = 180;        ///< Reports an allocation's size.
            constexpr std::uint32_t MmQueryStatistics = 181;            ///< Reports memory statistics.
            constexpr std::uint32_t MmSetAddressProtect = 182;          ///< Changes pages' protection.
            constexpr std::uint32_t NtAllocateVirtualMemory = 184;      ///< Reserves or commits virtual memory.
            constexpr std::uint32_t NtFreeVirtualMemory = 199;          ///< Decommits or releases virtual memory.
            constexpr std::uint32_t NtQueryVirtualMemory = 217;         ///< Describes virtual memory.
        }

        /// Shared commit limit for the 32-bit guest. Each region still bounds its own allocations.
        ///
        /// @note With mod assets resident, BLACK hit the retail 64 MiB limit committing 500 KiB
        /// for Naszran Town's opening movie after leaving Naszran Foundry. Only contiguous
        /// allocations need to fit the physical window shared with the GPU.
        constexpr std::uint32_t CommitPages = space::PagesFor(4ull << 30);

        /// The bytes at the top of the physical window set aside for the GPU at boot.
        constexpr std::uint32_t InstanceMemorySize = 0x10000;
        /// The end of the physical window, exclusive; MmClaimGpuInstanceMemory returns it.
        constexpr bjit::guest::Address PhysicalEnd = space::PhysicalBase + space::PhysicalSize;
        /// The start of the physical memory contiguous memory comes from, past the kernel's data.
        constexpr bjit::guest::Address ContiguousBase = space::PhysicalBase + space::KernelDataSize;

        /// What MmQueryStatistics reports, laid out as MM_STATISTICS. Only the length and the
        /// page counts of the physical budget are filled; the rest stay 0.
        struct MemoryStatistics
        {
            std::uint32_t Length;                      ///< The structure's bytes, which the title sets before the call.
            std::uint32_t TotalPhysicalPages;          ///< The pages of RAM.
            std::uint32_t AvailablePages;              ///< The pages of RAM not charged.
            std::uint32_t VirtualMemoryBytesCommitted; ///< The bytes of virtual memory committed.
            std::uint32_t VirtualMemoryBytesReserved;  ///< The bytes of virtual memory reserved.
            std::uint32_t CachePagesCommitted;         ///< The pages the file cache holds.
            std::uint32_t PoolPagesCommitted;          ///< The pages the pool holds.
            std::uint32_t StackPagesCommitted;         ///< The pages kernel stacks hold.
            std::uint32_t ImagePagesCommitted;         ///< The pages images hold.
        };

        static_assert(sizeof(MemoryStatistics) == 0x24);
    }

    void MemoryManager::LogContiguous(std::uint32_t size, bjit::guest::Address address) const
    {
        if (address != 0)
        {
            log.Print(LogCategory::Memory, "contiguous alloc 0x{:08X}, {} KB", address, size / 1024);
        }
        else
        {
            log.Print(LogCategory::Memory, "contiguous alloc failed, {} KB", size / 1024);
        }
    }

    MemoryManager::MemoryManager(bjit::guest::Machine& guestMachine, const Log& logSink) :
        machine(guestMachine),
        log(logSink),
        physical(CommitPages),
        kernelData(guestMachine),
        system(guestMachine, physical, space::SystemBase, space::SystemSize),
        physicalWindow(guestMachine, physical, ContiguousBase, space::PhysicalSize - space::KernelDataSize, space::WriteCombined(ContiguousBase)),
        pool(system),
        contiguous(physicalWindow),
        virtualMemory(guestMachine, physical)
    {
    }

    bjit::Result<void> MemoryManager::Initialize()
    {
        if (auto reserved = kernelData.Reserve(); !reserved)
        {
            return reserved;
        }
        static_cast<void>(physical.Charge(space::KernelDataSize / space::PageSize));
        if (auto reserved = system.Reserve(); !reserved)
        {
            return reserved;
        }
        if (auto reserved = physicalWindow.Reserve(); !reserved)
        {
            return reserved;
        }
        if (!physicalWindow.Allocate(InstanceMemorySize / space::PageSize, space::PageSize, { PhysicalEnd - InstanceMemorySize, PhysicalEnd - 1 }))
        {
            return bjit::Fail(bjit::ErrorCode::OutOfMemory, "cannot set aside the GPU instance memory");
        }
        const bjit::xbe::File& image = *machine.GetExecutable();
        virtualMemory.AddImage(image.GetBaseAddress(), image.GetImageSize());
        return {};
    }

    void MemoryManager::BindExports(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        // PVOID ExAllocatePoolWithTag(SIZE_T NumberOfBytes, ULONG Tag)
        exports.Bind(ordinal::ExAllocatePoolWithTag, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            frame.SetResult(pool.Allocate(frame.GetArgument(0)));
        });
        // VOID ExFreePool(PVOID P)
        exports.Bind(ordinal::ExFreePool, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            pool.Free(frame.GetArgument(0));
        });
        // ULONG ExQueryPoolBlockSize(PVOID PoolBlock)
        exports.Bind(ordinal::ExQueryPoolBlockSize, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(pool.BlockSize(frame.GetArgument(0)));
        });

        // PVOID MmAllocateContiguousMemory(SIZE_T NumberOfBytes)
        exports.Bind(ordinal::MmAllocateContiguousMemory, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::guest::Address address = contiguous.Allocate(frame.GetArgument(0), 0, 0xFFFFFFFF, 0, memory::ReadWrite);
            LogContiguous(frame.GetArgument(0), address);
            frame.SetResult(address);
        });
        // PVOID MmAllocateContiguousMemoryEx(SIZE_T NumberOfBytes, ULONG_PTR LowestAcceptableAddress,
        //     ULONG_PTR HighestAcceptableAddress, ULONG_PTR Alignment, ULONG ProtectionType)
        exports.Bind(ordinal::MmAllocateContiguousMemoryEx, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const std::uint32_t protect = frame.GetArgument(4);
            const bjit::guest::Address address = memory::IsValidProtect(protect) ? contiguous.Allocate(frame.GetArgument(0), frame.GetArgument(1), frame.GetArgument(2), frame.GetArgument(3), protect) : 0;
            LogContiguous(frame.GetArgument(0), address);
            frame.SetResult(address);
        });
        // VOID MmFreeContiguousMemory(PVOID BaseAddress)
        exports.Bind(ordinal::MmFreeContiguousMemory, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            contiguous.Free(frame.GetArgument(0));
            log.Print(LogCategory::Memory, "contiguous free 0x{:08X}", frame.GetArgument(0));
        });
        // PVOID MmClaimGpuInstanceMemory(SIZE_T NumberOfBytes, SIZE_T* NumberOfPaddingBytes)
        exports.Bind(ordinal::MmClaimGpuInstanceMemory, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            if (const bjit::guest::Address padding = frame.GetArgument(1))
            {
                bjit::guest::Store<std::uint32_t>(padding, 0);
            }
            frame.SetResult(PhysicalEnd);
        });
        // ULONG_PTR MmGetPhysicalAddress(PVOID BaseAddress)
        exports.Bind(ordinal::MmGetPhysicalAddress, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            // Only the physical window and its write-combined view have physical addresses;
            // elsewhere hardware that would use them is not emulated, so the address passes
            // through unchanged.
            const bjit::guest::Address address = frame.GetArgument(0);
            if (address >= space::PhysicalBase && address < PhysicalEnd)
            {
                frame.SetResult(address - space::PhysicalBase);
            }
            else if (address >= space::WriteCombinedBase && address - space::WriteCombinedBase < space::PhysicalSize)
            {
                frame.SetResult(address - space::WriteCombinedBase);
            }
            else
            {
                frame.SetResult(address);
            }
        });
        // VOID MmLockUnlockBufferPages(PVOID BaseAddress, SIZE_T NumberOfBytes, BOOLEAN UnlockPages)
        // VOID MmLockUnlockPhysicalPage(ULONG_PTR PhysicalAddress, BOOLEAN UnlockPage)
        // VOID MmPersistContiguousMemory(PVOID BaseAddress, SIZE_T NumberOfBytes, BOOLEAN Persist)
        // Pages never move or page out here, and persisting across a reboot is the embedder's.
        exports.Bind(ordinal::MmLockUnlockBufferPages, CallingConvention::Stdcall, 3, [](CallFrame&)
        {
        });
        exports.Bind(ordinal::MmLockUnlockPhysicalPage, CallingConvention::Stdcall, 2, [](CallFrame&)
        {
        });
        exports.Bind(ordinal::MmPersistContiguousMemory, CallingConvention::Stdcall, 3, [](CallFrame&)
        {
        });
        // ULONG MmQueryAddressProtect(PVOID VirtualAddress)
        exports.Bind(ordinal::MmQueryAddressProtect, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::guest::Address address = frame.GetArgument(0);
            std::uint32_t protect = 0;
            if (contiguous.Contains(address))
            {
                protect = contiguous.ProtectAt(address);
            }
            else if (system.Contains(address))
            {
                protect = memory::ReadWrite;
            }
            else
            {
                virtualMemory.ProtectAt(address, protect);
            }
            frame.SetResult(protect);
        });
        // SIZE_T MmQueryAllocationSize(PVOID BaseAddress)
        exports.Bind(ordinal::MmQueryAllocationSize, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::guest::Address address = frame.GetArgument(0);
            std::uint32_t size = 0;
            std::uint32_t protect = 0;
            if (!contiguous.Query(address, size, protect))
            {
                virtualMemory.AllocationSize(address, size);
            }
            frame.SetResult(size);
        });
        // NTSTATUS MmQueryStatistics(PMM_STATISTICS MemoryStatistics)
        exports.Bind(ordinal::MmQueryStatistics, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::guest::Address out = frame.GetArgument(0);
            if (out == 0 || bjit::guest::Load<std::uint32_t>(out) != sizeof(MemoryStatistics))
            {
                frame.SetResult(status::InvalidParameter);
                return;
            }
            MemoryStatistics statistics{};
            statistics.Length = sizeof(MemoryStatistics);
            statistics.TotalPhysicalPages = physical.GetTotalPages();
            statistics.AvailablePages = physical.GetAvailablePages();
            bjit::guest::Store(out, statistics);
            frame.SetResult(status::Success);
        });
        // VOID MmSetAddressProtect(PVOID BaseAddress, ULONG NumberOfBytes, ULONG NewProtect)
        exports.Bind(ordinal::MmSetAddressProtect, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const bjit::guest::Address address = frame.GetArgument(0);
            if (!contiguous.SetProtect(address, frame.GetArgument(2)))
            {
                virtualMemory.SetProtect(address, frame.GetArgument(1), frame.GetArgument(2));
            }
        });

        // NTSTATUS NtAllocateVirtualMemory(PVOID* BaseAddress, ULONG_PTR ZeroBits,
        //     PSIZE_T RegionSize, ULONG AllocationType, ULONG Protect)
        exports.Bind(ordinal::NtAllocateVirtualMemory, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const bjit::guest::Address baseOut = frame.GetArgument(0);
            const bjit::guest::Address sizeOut = frame.GetArgument(2);
            bjit::guest::Address base = bjit::guest::Load<bjit::guest::Address>(baseOut);
            std::uint32_t size = bjit::guest::Load<std::uint32_t>(sizeOut);
            const std::uint32_t result = virtualMemory.Allocate(base, size, frame.GetArgument(3), frame.GetArgument(4));
            if (result == status::Success)
            {
                bjit::guest::Store(baseOut, base);
                bjit::guest::Store(sizeOut, size);
                log.Print(LogCategory::Memory, "virtual {} 0x{:08X}, {} KB, type 0x{:X}, protect 0x{:X}", (frame.GetArgument(3) & memory::Commit) != 0 ? "commit" : "reserve", base, size / 1024, frame.GetArgument(3), frame.GetArgument(4));
            }
            else
            {
                log.Print(LogCategory::Memory, "virtual alloc failed 0x{:08X}, {} KB, status 0x{:08X}", base, size / 1024, result);
            }
            frame.SetResult(result);
        });
        // NTSTATUS NtFreeVirtualMemory(PVOID* BaseAddress, PSIZE_T RegionSize, ULONG FreeType)
        exports.Bind(ordinal::NtFreeVirtualMemory, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const bjit::guest::Address baseOut = frame.GetArgument(0);
            const bjit::guest::Address sizeOut = frame.GetArgument(1);
            bjit::guest::Address base = bjit::guest::Load<bjit::guest::Address>(baseOut);
            std::uint32_t size = bjit::guest::Load<std::uint32_t>(sizeOut);
            const std::uint32_t result = virtualMemory.Free(base, size, frame.GetArgument(2));
            if (result == status::Success)
            {
                bjit::guest::Store(baseOut, base);
                bjit::guest::Store(sizeOut, size);
                log.Print(LogCategory::Memory, "virtual {} 0x{:08X}, {} KB", (frame.GetArgument(2) & memory::Release) != 0 ? "release" : "decommit", base, size / 1024);
            }
            frame.SetResult(result);
        });
        // NTSTATUS NtQueryVirtualMemory(PVOID BaseAddress, PMEMORY_BASIC_INFORMATION Buffer)
        exports.Bind(ordinal::NtQueryVirtualMemory, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            MemoryInformation information{};
            const std::uint32_t result = virtualMemory.Query(frame.GetArgument(0), information);
            if (result == status::Success)
            {
                bjit::guest::Store(frame.GetArgument(1), information);
            }
            frame.SetResult(result);
        });
    }
}
