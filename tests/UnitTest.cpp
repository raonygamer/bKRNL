#include "Check.hpp"

#include <bkrnl/crypto/SHA1.hpp>
#include <bkrnl/rtl/DOSErrors.hpp>
#include <bkrnl/rtl/TimeFields.hpp>

#include <string_view>

namespace bkrnl::tests
{
    namespace
    {
        /// @param text Text.
        /// @return Its bytes, without a terminator.
        std::span<const std::uint8_t> BytesOf(std::string_view text)
        {
            return { reinterpret_cast<const std::uint8_t*>(text.data()), text.size() };
        }

        /// Whether a digest is the one written in hex.
        ///
        /// @param digest The digest.
        /// @param hex Its expected bytes, two lowercase hex digits each.
        /// @return True where they match.
        bool DigestIs(const SHA1::Digest& digest, std::string_view hex)
        {
            constexpr char Digits[] = "0123456789abcdef";
            for (std::size_t i = 0; i < digest.size(); i++)
            {
                if (hex[i * 2] != Digits[digest[i] >> 4] || hex[i * 2 + 1] != Digits[digest[i] & 15])
                {
                    return false;
                }
            }
            return true;
        }

        /// Checks SHA1 and HMACSHA1 against published test vectors, a hash updated in parts
        /// among them.
        const TestCase HashesMatchVectors("SHA-1 and HMAC-SHA1 match the published test vectors", []
        {
            SHA1 hash;
            hash.Update(BytesOf("abc"));
            BKRNL_CHECK(DigestIs(hash.Finish(), "a9993e364706816aba3e25717850c26c9cd0d89d"));
            SHA1 split;
            split.Update(BytesOf("abcdbcdecdefdefgefghfghighij"));
            split.Update(BytesOf("hijkijkljklmklmnlmnomnopnopq"));
            BKRNL_CHECK(DigestIs(split.Finish(), "84983e441c3bd26ebaae4aa1f95129e5e54670f1"));
            // RFC 2202, test case 2, with the data split across both inputs.
            BKRNL_CHECK(DigestIs(HMACSHA1(BytesOf("Jefe"), BytesOf("what do ya want "), BytesOf("for nothing?")), "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79"));
        });

        /// Checks TimeOf and TimeFieldsOf convert a time both ways, weekday included, and
        /// that TimeOf rejects fields out of range and dates that do not exist.
        const TestCase ConvertsTimeFields("System times convert to calendar fields and back", []
        {
            // 2005-02-28 13:45:30.250, a Monday.
            const TimeFields fields{ 2005, 2, 28, 13, 45, 30, 250, 0 };
            const auto time = TimeOf(fields);
            BKRNL_CHECK(time);
            const TimeFields back = TimeFieldsOf(*time);
            BKRNL_CHECK(back.Year == 2005 && back.Month == 2 && back.Day == 28);
            BKRNL_CHECK(back.Hour == 13 && back.Minute == 45 && back.Second == 30 && back.Milliseconds == 250);
            BKRNL_CHECK(back.Weekday == 1);
            BKRNL_CHECK(TimeOf(TimeFields{ 0, 0, 0, 0, 0, 0, 0, 0 }) == std::nullopt);
            BKRNL_CHECK(TimeOf(TimeFields{ 2005, 2, 29, 0, 0, 0, 0, 0 }) == std::nullopt);
            BKRNL_CHECK(TimeOf(TimeFields{ 1601, 1, 1, 0, 0, 0, 0, 1 }) == 0);
        });

        /// Checks DOSErrorOf maps NTSTATUS values from its table, Win32 errors carried in an
        /// NTSTATUS, and others to ERROR_MR_MID_NOT_FOUND.
        const TestCase ConvertsDOSErrors("NTSTATUS values convert to the errors XAPI reports", []
        {
            BKRNL_CHECK(DOSErrorOf(0) == 0);
            BKRNL_CHECK(DOSErrorOf(0xC0000034) == 2);
            BKRNL_CHECK(DOSErrorOf(0xC000003A) == 3);
            BKRNL_CHECK(DOSErrorOf(0x80000006) == 18);
            BKRNL_CHECK(DOSErrorOf(0xC0070057) == 87);
            BKRNL_CHECK(DOSErrorOf(0xC0DEDEAD) == 317);
        });
    }
}
