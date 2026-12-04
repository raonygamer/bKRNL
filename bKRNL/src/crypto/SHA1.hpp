#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace bkrnl
{
    // SHA-1, for the kernel's XcSHA and XcHMAC exports. The state is trivially copyable, so
    // it can live in the title's context buffer between calls.
    class SHA1
    {
    public:
        static constexpr std::size_t DigestSize = 20;
        static constexpr std::size_t BlockSize = 64;

        using Digest = std::array<std::uint8_t, DigestSize>;

        SHA1() noexcept;
        void update(std::span<const std::uint8_t> data) noexcept;
        Digest finish() noexcept;

    private:
        void compress(const std::uint8_t* block) noexcept;

        std::uint32_t m_State[5];
        std::uint64_t m_Length;
        std::uint8_t m_Buffer[BlockSize];
    };

    // HMAC-SHA1 of the concatenation of two inputs, as XcHMAC computes it.
    SHA1::Digest hmacSHA1(std::span<const std::uint8_t> key, std::span<const std::uint8_t> first, std::span<const std::uint8_t> second) noexcept;
}
