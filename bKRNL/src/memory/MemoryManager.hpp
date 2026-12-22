#pragma once

#include "Log.hpp"
#include "exports/ExportTable.hpp"
#include "memory/ContiguousMemory.hpp"
#include "memory/KernelData.hpp"
#include "memory/MemoryRegion.hpp"
#include "memory/PhysicalMemory.hpp"
#include "memory/Pool.hpp"
#include "memory/VirtualMemory.hpp"

#include <bjit/guest/Machine.hpp>

namespace bkrnl
{
    /// The kernel's memory: the physical budget, and the regions of the Xbox address space
    /// with their allocators.
    class MemoryManager
    {
    public:
        /// Makes the memory manager, reserving nothing yet: see Initialize.
        ///
        /// @param guestMachine The machine whose memory it manages, which must outlive it and
        ///        have the title's executable loaded by Initialize.
        /// @param logSink Where it tells of allocations, which must outlive it.
        MemoryManager(bjit::guest::Machine& guestMachine, const Log& logSink);

        /// Reserves the kernel's regions, sets aside the GPU's instance memory at the top of
        /// the physical window, and records the loaded image.
        ///
        /// @return Nothing, the machine's error when a region cannot be reserved, or
        ///         OutOfMemory when the instance memory cannot be set aside.
        bjit::Result<void> Initialize();
        /// Binds the pool (Ex), Mm and virtual memory (Nt) exports.
        ///
        /// @param exports The table to bind them in.
        void BindExports(ExportTable& exports);

        /// @return Whether physical memory is also seen write-combined, at
        ///         space::WriteCombinedBase.
        bool IsWriteCombinedMapped() const noexcept
        {
            return kernelData.IsMirrored() && physicalWindow.IsMirrored();
        }

        /// @return The shared commit budget.
        PhysicalMemory& GetPhysical() noexcept
        {
            return physical;
        }

        /// @return The kernel's variables in the first megabyte of physical memory.
        KernelData& GetKernelData() noexcept
        {
            return kernelData;
        }

        /// @return The system region, for kernel stacks and other whole pages of system memory.
        MemoryRegion& GetSystem() noexcept
        {
            return system;
        }

        /// @return The kernel pool.
        Pool& GetPool() noexcept
        {
            return pool;
        }

        /// @return The physically contiguous memory.
        ContiguousMemory& GetContiguous() noexcept
        {
            return contiguous;
        }

        /// @return The title's virtual address space.
        VirtualMemory& GetVirtualMemory() noexcept
        {
            return virtualMemory;
        }

    private:
        /// Tells of a contiguous allocation.
        ///
        /// @param size The bytes asked for.
        /// @param address Where they were allocated, or 0 where the allocation failed.
        void LogContiguous(std::uint32_t size, bjit::guest::Address address) const;

        bjit::guest::Machine& machine; ///< The machine whose memory it manages.
        const Log& log;                ///< Where it tells of allocations.
        PhysicalMemory physical;       ///< Commit budget shared by all regions.
        KernelData kernelData;         ///< The kernel's variables in the first megabyte.
        MemoryRegion system;           ///< The system range, for kernel stacks and the pool.
        /// Physical memory above the kernel's megabyte, mirrored in the write-combined view.
        MemoryRegion physicalWindow;
        Pool pool;                   ///< The kernel pool, in the system region.
        ContiguousMemory contiguous; ///< Contiguous memory, in the physical window.
        VirtualMemory virtualMemory; ///< The title's virtual address space.
    };
}
