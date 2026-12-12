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

        std::span<const std::uint8_t> titleBytes(bjit::guest::Address address, std::uint32_t size)
        {
            return { bjit::guest::ToPointer<const std::uint8_t>(address), size };
        }
    }

    void bindCryptoExports(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        // VOID XcSHAInit(PUCHAR pbSHAContext)
        exports.bind(ordinal::XcSHAInit, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            bjit::guest::Store(frame.GetArgument(0), SHA1());
        });
        // VOID XcSHAUpdate(PUCHAR pbSHAContext, PUCHAR pbInput, ULONG dwInputLength)
        exports.bind(ordinal::XcSHAUpdate, CallingConvention::Stdcall, 3, [](CallFrame& frame)
        {
            auto hash = bjit::guest::Load<SHA1>(frame.GetArgument(0));
            hash.update(titleBytes(frame.GetArgument(1), frame.GetArgument(2)));
            bjit::guest::Store(frame.GetArgument(0), hash);
        });
        // VOID XcSHAFinal(PUCHAR pbSHAContext, PUCHAR pbDigest)
        exports.bind(ordinal::XcSHAFinal, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            auto hash = bjit::guest::Load<SHA1>(frame.GetArgument(0));
            bjit::guest::Store(frame.GetArgument(1), hash.finish());
        });
        // VOID XcHMAC(PBYTE pbKeyMaterial, ULONG cbKeyMaterial, PBYTE pbData, ULONG cbData,
        //     PBYTE pbData2, ULONG cbData2, PBYTE HmacData)
        exports.bind(ordinal::XcHMAC, CallingConvention::Stdcall, 7, [](CallFrame& frame)
        {
            const auto digest = hmacSHA1(titleBytes(frame.GetArgument(0), frame.GetArgument(1)), titleBytes(frame.GetArgument(2), frame.GetArgument(3)), titleBytes(frame.GetArgument(4), frame.GetArgument(5)));
            bjit::guest::Store(frame.GetArgument(6), digest);
        });
    }
}
