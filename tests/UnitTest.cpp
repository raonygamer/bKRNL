#include "Check.hpp"

#include "crypto/SHA1.hpp"
#include "rtl/DOSErrors.hpp"
#include "rtl/TimeFields.hpp"

#include <string_view>

namespace bkrnl::tests
{
    namespace
    {
        std::span<const std::uint8_t> bytesOf(std::string_view text)
        {
            return { reinterpret_cast<const std::uint8_t*>(text.data()), text.size() };
        }

        bool digestIs(const SHA1::Digest& digest, std::string_view hex)
        {
            constexpr char digits[] = "0123456789abcdef";
            for (std::size_t i = 0; i < digest.size(); i++)
            {
                if (hex[i * 2] != digits[digest[i] >> 4] || hex[i * 2 + 1] != digits[digest[i] & 15])
                {
                    return false;
                }
            }
            return true;
        }

        const TestCase s_SHA1("SHA-1 and HMAC-SHA1 match the published test vectors", []
        {
            SHA1 hash;
            hash.update(bytesOf("abc"));
            BKRNL_CHECK(digestIs(hash.finish(), "a9993e364706816aba3e25717850c26c9cd0d89d"));
            SHA1 split;
            split.update(bytesOf("abcdbcdecdefdefgefghfghighij"));
            split.update(bytesOf("hijkijkljklmklmnlmnomnopnopq"));
            BKRNL_CHECK(digestIs(split.finish(), "84983e441c3bd26ebaae4aa1f95129e5e54670f1"));
            // RFC 2202, test case 2, with the data split across both inputs.
            BKRNL_CHECK(digestIs(hmacSHA1(bytesOf("Jefe"), bytesOf("what do ya want "), bytesOf("for nothing?")), "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79"));
        });

        const TestCase s_TimeFields("System times convert to calendar fields and back", []
        {
            // 2005-02-28 13:45:30.250, a Monday.
            const TimeFields fields{ 2005, 2, 28, 13, 45, 30, 250, 0 };
            const auto time = timeOf(fields);
            BKRNL_CHECK(time);
            const TimeFields back = timeFieldsOf(*time);
            BKRNL_CHECK(back.Year == 2005 && back.Month == 2 && back.Day == 28);
            BKRNL_CHECK(back.Hour == 13 && back.Minute == 45 && back.Second == 30 && back.Milliseconds == 250);
            BKRNL_CHECK(back.Weekday == 1);
            BKRNL_CHECK(timeOf(TimeFields{ 0, 0, 0, 0, 0, 0, 0, 0 }) == std::nullopt);
            BKRNL_CHECK(timeOf(TimeFields{ 2005, 2, 29, 0, 0, 0, 0, 0 }) == std::nullopt);
            BKRNL_CHECK(timeOf(TimeFields{ 1601, 1, 1, 0, 0, 0, 0, 1 }) == 0);
        });

        const TestCase s_DOSErrors("NTSTATUS values convert to the errors XAPI reports", []
        {
            BKRNL_CHECK(dosErrorOf(0) == 0);
            BKRNL_CHECK(dosErrorOf(0xC0000034) == 2);
            BKRNL_CHECK(dosErrorOf(0xC000003A) == 3);
            BKRNL_CHECK(dosErrorOf(0x80000006) == 18);
            BKRNL_CHECK(dosErrorOf(0xC0070057) == 87);
            BKRNL_CHECK(dosErrorOf(0xC0DEDEAD) == 317);
        });
    }
}
