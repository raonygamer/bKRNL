#pragma once

#include "exports/ExportTable.hpp"
#include "memory/ContiguousMemory.hpp"
#include "memory/KernelData.hpp"
#include "memory/MemoryRegion.hpp"
#include "memory/PhysicalMemory.hpp"
#include "memory/Pool.hpp"
#include "memory/VirtualMemory.hpp"

#include <bjit/Recompiler.hpp>

namespace bkrnl
{
    // The kernel's memory: the physical budget, and the regions of the Xbox address space
    // with their allocators.
    class MemoryManager
    {
    public:
        explicit MemoryManager(bjit::Recompiler& recompiler);

        // Reserves the kernel's regions and records the loaded image.
        bjit::Result<void> initialize();
        void bindExports(ExportTable& exports);

        // Whether physical memory is also seen write-combined, at space::WriteCombinedBase.
        bool writeCombinedMapped() const noexcept
        {
            return m_Data.mirrored() && m_PhysicalWindow.mirrored();
        }

        PhysicalMemory& physical() noexcept
        {
            return m_Physical;
        }

        KernelData& data() noexcept
        {
            return m_Data;
        }

        // Kernel stacks and other whole pages of system memory.
        MemoryRegion& system() noexcept
        {
            return m_System;
        }

        Pool& pool() noexcept
        {
            return m_Pool;
        }

        ContiguousMemory& contiguous() noexcept
        {
            return m_Contiguous;
        }

        VirtualMemory& virtualMemory() noexcept
        {
            return m_Virtual;
        }

    private:
        bjit::Recompiler& m_Recompiler;
        PhysicalMemory m_Physical;
        KernelData m_Data;
        MemoryRegion m_System;
        MemoryRegion m_PhysicalWindow;
        Pool m_Pool;
        ContiguousMemory m_Contiguous;
        VirtualMemory m_Virtual;
    };
}
