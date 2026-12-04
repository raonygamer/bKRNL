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
        constexpr bjit::Address s_PhysicalEnd = space::PhysicalBase + space::PhysicalSize;
        constexpr bjit::Address s_ContiguousBase = space::PhysicalBase + space::KernelDataSize;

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

    void MemoryManager::logContiguous(std::uint32_t size, bjit::Address address) const
    {
        if (address != 0)
        {
            m_Log.print(LogCategory::Memory, "allocated {} KB of contiguous memory at 0x{:08X}", size / 1024, address);
        }
        else
        {
            m_Log.print(LogCategory::Memory, "could not allocate {} KB of contiguous memory", size / 1024);
        }
    }

    MemoryManager::MemoryManager(bjit::Recompiler& recompiler, const Log& log) :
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
        const bjit::XBEImage& image = *m_Recompiler.image();
        m_Virtual.addImage(image.baseAddress(), image.imageSize());
        return {};
    }

    void MemoryManager::bindExports(ExportTable& exports)
    {
        using bjit::CallFrame;
        using bjit::CallingConvention;

        // PVOID ExAllocatePoolWithTag(SIZE_T NumberOfBytes, ULONG Tag)
        exports.bind(ordinal::ExAllocatePoolWithTag, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            frame.returns(m_Pool.allocate(frame.argument(0)));
        });
        // VOID ExFreePool(PVOID P)
        exports.bind(ordinal::ExFreePool, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            m_Pool.free(frame.argument(0));
        });
        // ULONG ExQueryPoolBlockSize(PVOID PoolBlock)
        exports.bind(ordinal::ExQueryPoolBlockSize, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            frame.returns(m_Pool.blockSize(frame.argument(0)));
        });

        // PVOID MmAllocateContiguousMemory(SIZE_T NumberOfBytes)
        exports.bind(ordinal::MmAllocateContiguousMemory, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::Address address = m_Contiguous.allocate(frame.argument(0), 0, 0xFFFFFFFF, 0, memory::ReadWrite);
            logContiguous(frame.argument(0), address);
            frame.returns(address);
        });
        // PVOID MmAllocateContiguousMemoryEx(SIZE_T NumberOfBytes, ULONG_PTR LowestAcceptableAddress,
        //     ULONG_PTR HighestAcceptableAddress, ULONG_PTR Alignment, ULONG ProtectionType)
        exports.bind(ordinal::MmAllocateContiguousMemoryEx, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const std::uint32_t protect = frame.argument(4);
            const bjit::Address address = memory::isValidProtect(protect) ? m_Contiguous.allocate(frame.argument(0), frame.argument(1), frame.argument(2), frame.argument(3), protect) : 0;
            logContiguous(frame.argument(0), address);
            frame.returns(address);
        });
        // VOID MmFreeContiguousMemory(PVOID BaseAddress)
        exports.bind(ordinal::MmFreeContiguousMemory, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            m_Contiguous.free(frame.argument(0));
            m_Log.print(LogCategory::Memory, "freed contiguous memory at 0x{:08X}", frame.argument(0));
        });
        // PVOID MmClaimGpuInstanceMemory(SIZE_T NumberOfBytes, SIZE_T* NumberOfPaddingBytes)
        exports.bind(ordinal::MmClaimGpuInstanceMemory, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            if (const bjit::Address padding = frame.argument(1))
            {
                bjit::store<std::uint32_t>(padding, 0);
            }
            frame.returns(s_PhysicalEnd);
        });
        // ULONG_PTR MmGetPhysicalAddress(PVOID BaseAddress)
        exports.bind(ordinal::MmGetPhysicalAddress, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            // Only the physical window and its write-combined view have physical addresses;
            // elsewhere hardware that would use them is not emulated, so the address passes
            // through unchanged.
            const bjit::Address address = frame.argument(0);
            if (address >= space::PhysicalBase && address < s_PhysicalEnd)
            {
                frame.returns(address - space::PhysicalBase);
            }
            else if (address >= space::WriteCombinedBase && address - space::WriteCombinedBase < space::PhysicalSize)
            {
                frame.returns(address - space::WriteCombinedBase);
            }
            else
            {
                frame.returns(address);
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
            const bjit::Address address = frame.argument(0);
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
            frame.returns(protect);
        });
        // SIZE_T MmQueryAllocationSize(PVOID BaseAddress)
        exports.bind(ordinal::MmQueryAllocationSize, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::Address address = frame.argument(0);
            std::uint32_t size = 0;
            std::uint32_t protect = 0;
            if (!m_Contiguous.query(address, size, protect))
            {
                m_Virtual.allocationSize(address, size);
            }
            frame.returns(size);
        });
        // VOID MmQueryStatistics(PMM_STATISTICS MemoryStatistics)
        exports.bind(ordinal::MmQueryStatistics, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            const bjit::Address out = frame.argument(0);
            if (out == 0 || bjit::load<std::uint32_t>(out) != sizeof(MemoryStatistics))
            {
                frame.returns(status::InvalidParameter);
                return;
            }
            MemoryStatistics statistics{};
            statistics.Length = sizeof(MemoryStatistics);
            statistics.TotalPhysicalPages = m_Physical.totalPages();
            statistics.AvailablePages = m_Physical.availablePages();
            bjit::store(out, statistics);
            frame.returns(status::Success);
        });
        // VOID MmSetAddressProtect(PVOID BaseAddress, ULONG NumberOfBytes, ULONG NewProtect)
        exports.bind(ordinal::MmSetAddressProtect, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const bjit::Address address = frame.argument(0);
            if (!m_Contiguous.setProtect(address, frame.argument(2)))
            {
                m_Virtual.setProtect(address, frame.argument(1), frame.argument(2));
            }
        });

        // NTSTATUS NtAllocateVirtualMemory(PVOID* BaseAddress, ULONG_PTR ZeroBits,
        //     PSIZE_T RegionSize, ULONG AllocationType, ULONG Protect)
        exports.bind(ordinal::NtAllocateVirtualMemory, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            const bjit::Address baseOut = frame.argument(0);
            const bjit::Address sizeOut = frame.argument(2);
            bjit::Address base = bjit::load<bjit::Address>(baseOut);
            std::uint32_t size = bjit::load<std::uint32_t>(sizeOut);
            const std::uint32_t result = m_Virtual.allocate(base, size, frame.argument(3), frame.argument(4));
            if (result == status::Success)
            {
                bjit::store(baseOut, base);
                bjit::store(sizeOut, size);
                m_Log.print(LogCategory::Memory, "{} {} KB of virtual memory at 0x{:08X} · type 0x{:X}, protect 0x{:X}", (frame.argument(3) & memory::Commit) != 0 ? "committed" : "reserved", size / 1024, base, frame.argument(3), frame.argument(4));
            }
            else
            {
                m_Log.print(LogCategory::Memory, "could not allocate {} KB of virtual memory at 0x{:08X} · status 0x{:08X}", size / 1024, base, result);
            }
            frame.returns(result);
        });
        // NTSTATUS NtFreeVirtualMemory(PVOID* BaseAddress, PSIZE_T RegionSize, ULONG FreeType)
        exports.bind(ordinal::NtFreeVirtualMemory, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            const bjit::Address baseOut = frame.argument(0);
            const bjit::Address sizeOut = frame.argument(1);
            bjit::Address base = bjit::load<bjit::Address>(baseOut);
            std::uint32_t size = bjit::load<std::uint32_t>(sizeOut);
            const std::uint32_t result = m_Virtual.free(base, size, frame.argument(2));
            if (result == status::Success)
            {
                bjit::store(baseOut, base);
                bjit::store(sizeOut, size);
                m_Log.print(LogCategory::Memory, "{} {} KB of virtual memory at 0x{:08X}", (frame.argument(2) & memory::Release) != 0 ? "released" : "decommitted", size / 1024, base);
            }
            frame.returns(result);
        });
        // NTSTATUS NtQueryVirtualMemory(PVOID BaseAddress, PMEMORY_BASIC_INFORMATION Buffer)
        exports.bind(ordinal::NtQueryVirtualMemory, CallingConvention::Stdcall, 2, [this](CallFrame& frame)
        {
            MemoryInformation information{};
            const std::uint32_t result = m_Virtual.query(frame.argument(0), information);
            if (result == status::Success)
            {
                bjit::store(frame.argument(1), information);
            }
            frame.returns(result);
        });
    }
}
