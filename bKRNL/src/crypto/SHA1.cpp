#include <bkrnl/crypto/SHA1.hpp>

#include <bit>
#include <cstring>

namespace bkrnl
{
    SHA1::SHA1() noexcept :
        state{ 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 },
        length(0),
        buffer{}
    {
    }

    void SHA1::Compress(const std::uint8_t* block) noexcept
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
        std::uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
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
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
    }

    void SHA1::Update(std::span<const std::uint8_t> data) noexcept
    {
        std::size_t buffered = length % BlockSize;
        length += data.size();
        std::size_t offset = 0;
        if (buffered != 0)
        {
            const std::size_t take = std::min(BlockSize - buffered, data.size());
            std::memcpy(buffer + buffered, data.data(), take);
            offset = take;
            if (buffered + take < BlockSize)
            {
                return;
            }
            Compress(buffer);
        }
        for (; offset + BlockSize <= data.size(); offset += BlockSize)
        {
            Compress(data.data() + offset);
        }
        std::memcpy(buffer, data.data() + offset, data.size() - offset);
    }

    SHA1::Digest SHA1::Finish() noexcept
    {
        const std::uint64_t bits = length * 8;
        static constexpr std::uint8_t Padding[BlockSize] = { 0x80 };
        const std::size_t buffered = length % BlockSize;
        Update(std::span(Padding, (buffered < 56 ? 56 : 120) - buffered));
        std::uint8_t encodedLength[8];
        for (int i = 0; i < 8; i++)
        {
            encodedLength[i] = static_cast<std::uint8_t>(bits >> (56 - i * 8));
        }
        Update(encodedLength);
        Digest digest;
        for (int i = 0; i < 5; i++)
        {
            for (int j = 0; j < 4; j++)
            {
                digest[i * 4 + j] = static_cast<std::uint8_t>(state[i] >> (24 - j * 8));
            }
        }
        return digest;
    }

    SHA1::Digest HMACSHA1(std::span<const std::uint8_t> key, std::span<const std::uint8_t> first, std::span<const std::uint8_t> second) noexcept
    {
        std::uint8_t block[SHA1::BlockSize] = {};
        if (key.size() > SHA1::BlockSize)
        {
            SHA1 hashed;
            hashed.Update(key);
            const SHA1::Digest digest = hashed.Finish();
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
        inner.Update(pad);
        inner.Update(first);
        inner.Update(second);
        const SHA1::Digest innerDigest = inner.Finish();
        for (std::size_t i = 0; i < SHA1::BlockSize; i++)
        {
            pad[i] = block[i] ^ 0x5C;
        }
        SHA1 outer;
        outer.Update(pad);
        outer.Update(innerDigest);
        return outer.Finish();
    }
}
