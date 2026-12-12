#include "memory/MemoryManager.hpp"

#include "Status.hpp"
#include "memory/AddressSpace.hpp"

namespace bkrnl
{
    namespace
    {
        namespace ordinal
        {
            constexpr std::uint32_t ExAllocatePoolWithTag = 15;
            constexpr std::uint32_t ExFreePool = 17;
            constexpr std::uint32_t ExQueryPoolBlockSize = 23;
            constexpr std::uint32_t MmAllocateContiguousMemory = 165;
            constexpr std::uint32_t MmAllocateContiguousMemoryEx = 166;
            constexpr std::uint32_t MmClaimGpuInstanceMemory = 168;
            constexpr std::uint32_t MmFreeContiguousMemory = 171;
            constexpr std::uint32_t MmGetPhysicalAddress = 173;
            constexpr std::uint32_t MmLockUnlockBufferPages = 175;
            constexpr std::uint32_t MmLockUnlockPhysicalPage = 176;
            constexpr std::uint32_t MmPersistContiguousMemory = 178;
            constexpr std::uint32_t MmQueryAddressProtect = 179;
            constexpr std::uint32_t MmQueryAllocationSize = 180;
            constexpr std::uint32_t MmQueryStatistics = 181;
            constexpr std::uint32_t MmSetAddressProtect = 182;
            constexpr std::uint32_t NtAllocateVirtualMemory = 184;
            constexpr std::uint32_t NtFreeVirtualMemory = 199;
            constexpr std::uint32_t NtQueryVirtualMemory = 217;
        }

        // The GPU's instance memory: the top of RAM, set aside at boot.
        constexpr std::uint32_t s_InstanceMemorySize = 0x10000;
        constexpr bjit::guest::Address s_PhysicalEnd = space::PhysicalBase + space::PhysicalSize;
        constexpr bjit::guest::Address s_ContiguousBase = space::PhysicalBase + space::KernelDataSize;

        // MM_STATISTICS.
        struct MemoryStatistics
        {
            std::uint32_t Length;
            std::uint32_t TotalPhysicalPages;
            std::uint32_t AvailablePages;
            std::uint32_t VirtualMemoryBytesCommitted;
            std::uint32_t VirtualMemoryBytesReserved;
            std::uint32_t CachePagesCommitted;
            std::uint32_t PoolPagesCommitted;
            std::uint32_t StackPagesCommitted;
            std::uint32_t ImagePagesCommitted;
        };

        static_assert(sizeof(MemoryStatistics) == 0x24);
    }

    void MemoryManager::logContiguous(std::uint32_t size, bjit::guest::Address address) const
    {
        if (address != 0)
        {
            m_Log.print(LogCategory::Memory, "contiguous alloc 0x{:08X}, {} KB", address, size / 1024);
        }
        else
        {
            m_Log.print(LogCategory::Memory, "contiguous alloc failed, {} KB", size / 1024);
        }
    }

    MemoryManager::MemoryManager(bjit::guest::Machine& recompiler, const Log& log) :
        m_Recompiler(recompiler),
        m_Log(log),
        m_Physical(space::PhysicalSize / space::PageSize),
        m_Data(recompiler),
        m_System(recompiler, m_Physical, space::SystemBase, space::SystemSize),
        m_PhysicalWindow(recompiler, m_Physical, s_ContiguousBase, space::PhysicalSize - space::KernelDataSize, space::writeCombined(s_ContiguousBase)),
        m_Pool(m_System),
        m_Contiguous(m_PhysicalWindow),
        m_Virtual(recompiler, m_Physical)
    {
    }

    bjit::Result<void> MemoryManager::initialize()
    {
        if (auto reserved = m_Data.reserve(); !reserved)
        {
            return reserved;
        }
        static_cast<void>(m_Physical.charge(space::KernelDataSize / space::PageSize));
        if (auto reserved = m_System.reserve(); !reserved)
        {
            return reserved;
        }
        if (auto reserved = m_PhysicalWindow.reserve(); !reserved)
        {
            return reserved;
        }
        if (!m_PhysicalWindow.allocate(s_InstanceMemorySize / space::PageSize, space::PageSize, { s_PhysicalEnd - s_InstanceMemorySize, s_PhysicalEnd - 1 }))
        {
            return bjit::fail(bjit::ErrorCode::OutOfMemory, "cannot set aside the GPU instance memory");
        }
        const bjit::xbe::File& image = *m_Recompiler.GetExecutable();
        m_Virtual.addImage(image.GetBaseAddress(), image.GetImageSize());
        return {};
    }

    void MemoryManager::bindExports(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        // PVOID ExAllocatePoolWithTag(SIZE_T NumberOfBytes, ULONG Tag)
        exports.bind(ordinal::ExAllocatePoolWithTag, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            frame.SetResult(m_Pool.allocate(frame.GetArgument(0)));
        });
        // VOID ExFreePool(PVOID P)
        exports.bind(ordinal::ExFreePool, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            m_Pool.free(frame.GetArgument(0));
        });
        // ULONG ExQueryPoolBlockSize(PVOID PoolBlock)
        exports.bind(ordinal::ExQueryPoolBlockSize, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.SetResult(m_Pool.blockSize(frame.GetArgument(0)));
        });

        // PVOID MmAllocateContiguousMemory(SIZE_T NumberOfBytes)
        exports.bind(ordinal::MmAllocateContiguousMemory, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::guest::Address address = m_Contiguous.allocate(frame.GetArgument(0), 0, 0xFFFFFFFF, 0, memory::ReadWrite);
            logContiguous(frame.GetArgument(0), address);
            frame.SetResult(address);
        });
        // PVOID MmAllocateContiguousMemoryEx(SIZE_T NumberOfBytes, ULONG_PTR LowestAcceptableAddress,
        //     ULONG_PTR HighestAcceptableAddress, ULONG_PTR Alignment, ULONG ProtectionType)
        exports.bind(ordinal::MmAllocateContiguousMemoryEx, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const std::uint32_t protect = frame.GetArgument(4);
            const bjit::guest::Address address = memory::isValidProtect(protect) ? m_Contiguous.allocate(frame.GetArgument(0), frame.GetArgument(1), frame.GetArgument(2), frame.GetArgument(3), protect) : 0;
            logContiguous(frame.GetArgument(0), address);
            frame.SetResult(address);
        });
        // VOID MmFreeContiguousMemory(PVOID BaseAddress)
        exports.bind(ordinal::MmFreeContiguousMemory, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            m_Contiguous.free(frame.GetArgument(0));
            m_Log.print(LogCategory::Memory, "contiguous free 0x{:08X}", frame.GetArgument(0));
        });
        // PVOID MmClaimGpuInstanceMemory(SIZE_T NumberOfBytes, SIZE_T* NumberOfPaddingBytes)
        exports.bind(ordinal::MmClaimGpuInstanceMemory, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            if (const bjit::guest::Address padding = frame.GetArgument(1))
            {
                bjit::guest::Store<std::uint32_t>(padding, 0);
            }
            frame.SetResult(s_PhysicalEnd);
        });
        // ULONG_PTR MmGetPhysicalAddress(PVOID BaseAddress)
        exports.bind(ordinal::MmGetPhysicalAddress, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            // Only the physical window and its write-combined view have physical addresses;
            // elsewhere hardware that would use them is not emulated, so the address passes
            // through unchanged.
            const bjit::guest::Address address = frame.GetArgument(0);
            if (address >= space::PhysicalBase && address < s_PhysicalEnd)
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
        exports.bind(ordinal::MmLockUnlockBufferPages, CallingConvention::Stdcall, 3, [](CallFrame&)
        {
        });
        exports.bind(ordinal::MmLockUnlockPhysicalPage, CallingConvention::Stdcall, 2, [](CallFrame&)
        {
        });
        exports.bind(ordinal::MmPersistContiguousMemory, CallingConvention::Stdcall, 3, [](CallFrame&)
        {
        });
        // ULONG MmQueryAddressProtect(PVOID VirtualAddress)
        exports.bind(ordinal::MmQueryAddressProtect, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::guest::Address address = frame.GetArgument(0);
            std::uint32_t protect = 0;
            if (m_Contiguous.contains(address))
            {
                protect = m_Contiguous.protectAt(address);
            }
            else if (m_System.contains(address))
            {
                protect = memory::ReadWrite;
            }
            else
            {
                m_Virtual.protectAt(address, protect);
            }
            frame.SetResult(protect);
        });
        // SIZE_T MmQueryAllocationSize(PVOID BaseAddress)
        exports.bind(ordinal::MmQueryAllocationSize, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::guest::Address address = frame.GetArgument(0);
            std::uint32_t size = 0;
            std::uint32_t protect = 0;
            if (!m_Contiguous.query(address, size, protect))
            {
                m_Virtual.allocationSize(address, size);
            }
            frame.SetResult(size);
        });
        // VOID MmQueryStatistics(PMM_STATISTICS MemoryStatistics)
        exports.bind(ordinal::MmQueryStatistics, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::guest::Address out = frame.GetArgument(0);
            if (out == 0 || bjit::guest::Load<std::uint32_t>(out) != sizeof(MemoryStatistics))
            {
                frame.SetResult(status::InvalidParameter);
                return;
            }
            MemoryStatistics statistics{};
            statistics.Length = sizeof(MemoryStatistics);
            statistics.TotalPhysicalPages = m_Physical.totalPages();
            statistics.AvailablePages = m_Physical.availablePages();
            bjit::guest::Store(out, statistics);
            frame.SetResult(status::Success);
        });
        // VOID MmSetAddressProtect(PVOID BaseAddress, ULONG NumberOfBytes, ULONG NewProtect)
        exports.bind(ordinal::MmSetAddressProtect, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const bjit::guest::Address address = frame.GetArgument(0);
            if (!m_Contiguous.setProtect(address, frame.GetArgument(2)))
            {
                m_Virtual.setProtect(address, frame.GetArgument(1), frame.GetArgument(2));
            }
        });

        // NTSTATUS NtAllocateVirtualMemory(PVOID* BaseAddress, ULONG_PTR ZeroBits,
        //     PSIZE_T RegionSize, ULONG AllocationType, ULONG Protect)
        exports.bind(ordinal::NtAllocateVirtualMemory, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const bjit::guest::Address baseOut = frame.GetArgument(0);
            const bjit::guest::Address sizeOut = frame.GetArgument(2);
            bjit::guest::Address base = bjit::guest::Load<bjit::guest::Address>(baseOut);
            std::uint32_t size = bjit::guest::Load<std::uint32_t>(sizeOut);
            const std::uint32_t result = m_Virtual.allocate(base, size, frame.GetArgument(3), frame.GetArgument(4));
            if (result == status::Success)
            {
                bjit::guest::Store(baseOut, base);
                bjit::guest::Store(sizeOut, size);
                m_Log.print(LogCategory::Memory, "virtual {} 0x{:08X}, {} KB, type 0x{:X}, protect 0x{:X}", (frame.GetArgument(3) & memory::Commit) != 0 ? "commit" : "reserve", base, size / 1024, frame.GetArgument(3), frame.GetArgument(4));
            }
            else
            {
                m_Log.print(LogCategory::Memory, "virtual alloc failed 0x{:08X}, {} KB, status 0x{:08X}", base, size / 1024, result);
            }
            frame.SetResult(result);
        });
        // NTSTATUS NtFreeVirtualMemory(PVOID* BaseAddress, PSIZE_T RegionSize, ULONG FreeType)
        exports.bind(ordinal::NtFreeVirtualMemory, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const bjit::guest::Address baseOut = frame.GetArgument(0);
            const bjit::guest::Address sizeOut = frame.GetArgument(1);
            bjit::guest::Address base = bjit::guest::Load<bjit::guest::Address>(baseOut);
            std::uint32_t size = bjit::guest::Load<std::uint32_t>(sizeOut);
            const std::uint32_t result = m_Virtual.free(base, size, frame.GetArgument(2));
            if (result == status::Success)
            {
                bjit::guest::Store(baseOut, base);
                bjit::guest::Store(sizeOut, size);
                m_Log.print(LogCategory::Memory, "virtual {} 0x{:08X}, {} KB", (frame.GetArgument(2) & memory::Release) != 0 ? "release" : "decommit", base, size / 1024);
            }
            frame.SetResult(result);
        });
        // NTSTATUS NtQueryVirtualMemory(PVOID BaseAddress, PMEMORY_BASIC_INFORMATION Buffer)
        exports.bind(ordinal::NtQueryVirtualMemory, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            MemoryInformation information{};
            const std::uint32_t result = m_Virtual.query(frame.GetArgument(0), information);
            if (result == status::Success)
            {
                bjit::guest::Store(frame.GetArgument(1), information);
            }
            frame.SetResult(result);
        });
    }
}
