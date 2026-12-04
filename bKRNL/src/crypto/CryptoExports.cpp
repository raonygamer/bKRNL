#include "crypto/CryptoExports.hpp"

#include "crypto/SHA1.hpp"

#include <cstring>
#include <type_traits>

namespace bkrnl
{
    namespace
    {
        namespace ordinal
        {
            constexpr std::uint32_t XcSHAInit = 335;
            constexpr std::uint32_t XcSHAUpdate = 336;
            constexpr std::uint32_t XcSHAFinal = 337;
            constexpr std::uint32_t XcHMAC = 340;
        }

        // A_SHA_CTX, the title's buffer for a running hash, which holds the hash state.
        constexpr std::uint32_t s_ContextSize = 0x74;

        static_assert(std::is_trivially_copyable_v<SHA1> && sizeof(SHA1) <= s_ContextSize);

        std::span<const std::uint8_t> titleBytes(bjit::Address address, std::uint32_t size)
        {
            return { bjit::toPointer<const std::uint8_t>(address), size };
        }
    }

    void bindCryptoExports(ExportTable& exports)
    {
        using bjit::CallFrame;
        using bjit::CallingConvention;

        // VOID XcSHAInit(PUCHAR pbSHAContext)
        exports.bind(ordinal::XcSHAInit, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            bjit::store(frame.argument(0), SHA1());
        });
        // VOID XcSHAUpdate(PUCHAR pbSHAContext, PUCHAR pbInput, ULONG dwInputLength)
        exports.bind(ordinal::XcSHAUpdate, CallingConvention::Stdcall, 3, [](CallFrame& frame)
        {
            auto hash = bjit::load<SHA1>(frame.argument(0));
            hash.update(titleBytes(frame.argument(1), frame.argument(2)));
            bjit::store(frame.argument(0), hash);
        });
        // VOID XcSHAFinal(PUCHAR pbSHAContext, PUCHAR pbDigest)
        exports.bind(ordinal::XcSHAFinal, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            auto hash = bjit::load<SHA1>(frame.argument(0));
            bjit::store(frame.argument(1), hash.finish());
        });
        // VOID XcHMAC(PBYTE pbKeyMaterial, ULONG cbKeyMaterial, PBYTE pbData, ULONG cbData,
        //     PBYTE pbData2, ULONG cbData2, PBYTE HmacData)
        exports.bind(ordinal::XcHMAC, CallingConvention::Stdcall, 7, [](CallFrame& frame)
        {
            const auto digest = hmacSHA1(titleBytes(frame.argument(0), frame.argument(1)), titleBytes(frame.argument(2), frame.argument(3)), titleBytes(frame.argument(4), frame.argument(5)));
            bjit::store(frame.argument(6), digest);
        });
    }
}
