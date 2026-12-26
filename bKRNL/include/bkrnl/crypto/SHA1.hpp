#pragma once

#include <bkrnl/Export.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace bkrnl
{
    /// SHA-1, for the kernel's XcSHA and XcHMAC exports.
    ///
    /// The state is trivially copyable, so it can live in the title's context buffer between
    /// calls.
    class BKRNL_API SHA1
    {
    public:
        static constexpr std::size_t DigestSize = 20; ///< The bytes of a digest.
        static constexpr std::size_t BlockSize = 64;  ///< The bytes compressed at a time.

        /// A finished hash.
        using Digest = std::array<std::uint8_t, DigestSize>;

        /// Starts a hash of no bytes.
        SHA1() noexcept;
        /// Hashes more bytes, after those before.
        ///
        /// @param data The bytes.
        void Update(std::span<const std::uint8_t> data) noexcept;
        /// Pads the bytes hashed and finishes the hash.
        ///
        /// @return The digest.
        /// @note The hash is used up: start a new one for further bytes.
        Digest Finish() noexcept;

    private:
        /// Compresses a block into the state.
        ///
        /// @param block BlockSize bytes.
        void Compress(const std::uint8_t* block) noexcept;

        std::uint32_t state[5];         ///< The hash state, H0 to H4.
        std::uint64_t length;           ///< The bytes hashed so far.
        std::uint8_t buffer[BlockSize]; ///< The bytes of the block not yet compressed.
    };

    /// HMAC-SHA1 of the concatenation of two inputs, as XcHMAC computes it.
    ///
    /// @param key The key; one longer than a block is hashed first.
    /// @param first The first input.
    /// @param second The second input, hashed after the first.
    /// @return The HMAC.
    BKRNL_API SHA1::Digest HMACSHA1(std::span<const std::uint8_t> key, std::span<const std::uint8_t> first, std::span<const std::uint8_t> second) noexcept;
}
