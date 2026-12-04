#include "crypto/SHA1.hpp"

#include <bit>
#include <cstring>

namespace bkrnl
{
    SHA1::SHA1() noexcept :
        m_State{ 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 },
        m_Length(0),
        m_Buffer{}
    {
    }

    void SHA1::compress(const std::uint8_t* block) noexcept
    {
        std::uint32_t w[80];
        for (int i = 0; i < 16; i++)
        {
            w[i] = std::uint32_t(block[i * 4]) << 24 | std::uint32_t(block[i * 4 + 1]) << 16 | std::uint32_t(block[i * 4 + 2]) << 8 | block[i * 4 + 3];
        }
        for (int i = 16; i < 80; i++)
        {
            w[i] = std::rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }
        std::uint32_t a = m_State[0], b = m_State[1], c = m_State[2], d = m_State[3], e = m_State[4];
        for (int i = 0; i < 80; i++)
        {
            std::uint32_t f, k;
            if (i < 20)
            {
                f = (b & c) | (~b & d);
                k = 0x5A827999;
            }
            else if (i < 40)
            {
                f = b ^ c ^ d;
                k = 0x6ED9EBA1;
            }
            else if (i < 60)
            {
                f = (b & c) | (b & d) | (c & d);
                k = 0x8F1BBCDC;
            }
            else
            {
                f = b ^ c ^ d;
                k = 0xCA62C1D6;
            }
            const std::uint32_t t = std::rotl(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = std::rotl(b, 30);
            b = a;
            a = t;
        }
        m_State[0] += a;
        m_State[1] += b;
        m_State[2] += c;
        m_State[3] += d;
        m_State[4] += e;
    }

    void SHA1::update(std::span<const std::uint8_t> data) noexcept
    {
        std::size_t buffered = m_Length % BlockSize;
        m_Length += data.size();
        std::size_t offset = 0;
        if (buffered != 0)
        {
            const std::size_t take = std::min(BlockSize - buffered, data.size());
            std::memcpy(m_Buffer + buffered, data.data(), take);
            offset = take;
            if (buffered + take < BlockSize)
            {
                return;
            }
            compress(m_Buffer);
        }
        for (; offset + BlockSize <= data.size(); offset += BlockSize)
        {
            compress(data.data() + offset);
        }
        std::memcpy(m_Buffer, data.data() + offset, data.size() - offset);
    }

    SHA1::Digest SHA1::finish() noexcept
    {
        const std::uint64_t bits = m_Length * 8;
        static constexpr std::uint8_t padding[BlockSize] = { 0x80 };
        const std::size_t buffered = m_Length % BlockSize;
        update(std::span(padding, (buffered < 56 ? 56 : 120) - buffered));
        std::uint8_t length[8];
        for (int i = 0; i < 8; i++)
        {
            length[i] = static_cast<std::uint8_t>(bits >> (56 - i * 8));
        }
        update(length);
        Digest digest;
        for (int i = 0; i < 5; i++)
        {
            for (int j = 0; j < 4; j++)
            {
                digest[i * 4 + j] = static_cast<std::uint8_t>(m_State[i] >> (24 - j * 8));
            }
        }
        return digest;
    }

    SHA1::Digest hmacSHA1(std::span<const std::uint8_t> key, std::span<const std::uint8_t> first, std::span<const std::uint8_t> second) noexcept
    {
        std::uint8_t block[SHA1::BlockSize] = {};
        if (key.size() > SHA1::BlockSize)
        {
            SHA1 hashed;
            hashed.update(key);
            const SHA1::Digest digest = hashed.finish();
            std::memcpy(block, digest.data(), digest.size());
        }
        else
        {
            std::memcpy(block, key.data(), key.size());
        }
        std::uint8_t pad[SHA1::BlockSize];
        for (std::size_t i = 0; i < SHA1::BlockSize; i++)
        {
            pad[i] = block[i] ^ 0x36;
        }
        SHA1 inner;
        inner.update(pad);
        inner.update(first);
        inner.update(second);
        const SHA1::Digest innerDigest = inner.finish();
        for (std::size_t i = 0; i < SHA1::BlockSize; i++)
        {
            pad[i] = block[i] ^ 0x5C;
        }
        SHA1 outer;
        outer.update(pad);
        outer.update(innerDigest);
        return outer.finish();
    }
}
