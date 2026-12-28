#include "crypto/CryptoExports.hpp"

#include <bkrnl/crypto/SHA1.hpp>

#include <cstring>
#include <type_traits>

namespace bkrnl
{
    namespace
    {
        /// The export ordinals of the functions bound here, by the kernel's names for them.
        namespace ordinal
        {
            constexpr std::uint32_t XcSHAInit = 335;   ///< XcSHAInit's export ordinal.
            constexpr std::uint32_t XcSHAUpdate = 336; ///< XcSHAUpdate's export ordinal.
            constexpr std::uint32_t XcSHAFinal = 337;  ///< XcSHAFinal's export ordinal.
            constexpr std::uint32_t XcHMAC = 340;      ///< XcHMAC's export ordinal.
        }

        /// The size of A_SHA_CTX, the title's buffer for a running hash, which holds the
        /// SHA1 state between calls.
        constexpr std::uint32_t ContextSize = 0x74;

        static_assert(std::is_trivially_copyable_v<SHA1> && sizeof(SHA1) <= ContextSize);

        /// @param address The bytes' guest address.
        /// @param size Their count.
        /// @return The bytes, in place in title memory.
        std::span<const std::uint8_t> TitleBytes(bjit::guest::Address address, std::uint32_t size)
        {
            return { bjit::guest::ToPointer<const std::uint8_t>(address), size };
        }
    }

    void BindCryptoExports(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        // VOID XcSHAInit(PUCHAR pbSHAContext)
        exports.Bind(ordinal::XcSHAInit, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            bjit::guest::Store(frame.GetArgument(0), SHA1());
        });
        // VOID XcSHAUpdate(PUCHAR pbSHAContext, PUCHAR pbInput, ULONG dwInputLength)
        exports.Bind(ordinal::XcSHAUpdate, CallingConvention::Stdcall, 3, [](CallFrame& frame)
        {
            auto hash = bjit::guest::Load<SHA1>(frame.GetArgument(0));
            hash.Update(TitleBytes(frame.GetArgument(1), frame.GetArgument(2)));
            bjit::guest::Store(frame.GetArgument(0), hash);
        });
        // VOID XcSHAFinal(PUCHAR pbSHAContext, PUCHAR pbDigest)
        exports.Bind(ordinal::XcSHAFinal, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            auto hash = bjit::guest::Load<SHA1>(frame.GetArgument(0));
            bjit::guest::Store(frame.GetArgument(1), hash.Finish());
        });
        // VOID XcHMAC(PBYTE pbKeyMaterial, ULONG cbKeyMaterial, PBYTE pbData, ULONG cbData,
        //     PBYTE pbData2, ULONG cbData2, PBYTE HmacData)
        exports.Bind(ordinal::XcHMAC, CallingConvention::Stdcall, 7, [](CallFrame& frame)
        {
            const auto digest = HMACSHA1(TitleBytes(frame.GetArgument(0), frame.GetArgument(1)), TitleBytes(frame.GetArgument(2), frame.GetArgument(3)), TitleBytes(frame.GetArgument(4), frame.GetArgument(5)));
            bjit::guest::Store(frame.GetArgument(6), digest);
        });
    }
}
