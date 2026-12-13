#pragma once

#include <bjit/Error.hpp>
#include <bjit/guest/Machine.hpp>

#include <cstdint>
#include <mutex>

namespace bkrnl
{
    /// The kernel's variables that titles read: data exports and the structures they point
    /// to, in the first megabyte of physical memory as on the Xbox.
    ///
    /// Committed at once and never freed.
    ///
    /// @note Thread-safe.
    class KernelData
    {
    public:
        /// Makes the area, reserving nothing yet: see Reserve.
        ///
        /// @param guestMachine The machine whose memory it reserves, which must outlive it.
        explicit KernelData(bjit::guest::Machine& guestMachine) noexcept :
            machine(guestMachine)
        {
        }

        KernelData(const KernelData&) = delete;
        KernelData& operator=(const KernelData&) = delete;
        /// Releases the area where Reserve reserved it.
        ~KernelData();

        /// Reserves and commits the area, also seen in the write-combined view where the host
        /// can map it twice; see IsMirrored. Its first page stays uncommitted.
        ///
        /// @return Nothing, or the machine's error when the area cannot be reserved or
        ///         committed.
        bjit::Result<void> Reserve();

        /// @return Whether the area is also seen in the write-combined view.
        bool IsMirrored() const noexcept
        {
            return mirrored;
        }

        /// Takes zeroed bytes from the area.
        ///
        /// @param size The bytes wanted.
        /// @param alignment Their alignment, which must not be 0.
        /// @return Their address.
        /// @throws std::bad_alloc When the area is exhausted, which only a bug in the kernel
        ///         can cause.
        bjit::guest::Address Allocate(std::uint32_t size, std::uint32_t alignment = 8);

    private:
        bjit::guest::Machine& machine; ///< The machine whose memory the area is.
        bool reserved = false;         ///< Whether Reserve reserved the area.
        bool mirrored = false;         ///< Whether the area is also seen in the write-combined view.
        std::mutex mutex;              ///< Guards next.
        bjit::guest::Address next = 0; ///< The first address Allocate has not handed out.
    };
}
