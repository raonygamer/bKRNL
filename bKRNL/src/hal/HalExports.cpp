#include "hal/HalExports.hpp"

#include "Status.hpp"
#include "objects/ObjectAttributes.hpp"
#include "time/Clock.hpp"

#include <chrono>
#include <cstring>
#include <format>
#include <thread>

namespace bkrnl
{
    namespace
    {
        namespace ordinal
        {
            constexpr std::uint32_t AvGetSavedDataAddress = 1;
            constexpr std::uint32_t AvSendTVEncoderOption = 2;
            constexpr std::uint32_t AvSetDisplayMode = 3;
            constexpr std::uint32_t AvSetSavedDataAddress = 4;
            constexpr std::uint32_t ExQueryNonVolatileSetting = 24;
            constexpr std::uint32_t HalDiskCachePartitionCount = 40;
            constexpr std::uint32_t HalGetInterruptVector = 44;
            constexpr std::uint32_t HalReadWritePCISpace = 46;
            constexpr std::uint32_t HalRegisterShutdownNotification = 47;
            constexpr std::uint32_t HalReturnToFirmware = 49;
            constexpr std::uint32_t KeBugCheck = 95;
            constexpr std::uint32_t KeConnectInterrupt = 98;
            constexpr std::uint32_t KeDisconnectInterrupt = 100;
            constexpr std::uint32_t KeInitializeInterrupt = 109;
            constexpr std::uint32_t KeQuerySystemTime = 128;
            constexpr std::uint32_t KeStallExecutionProcessor = 151;
            constexpr std::uint32_t KeSynchronizeExecution = 153;
            constexpr std::uint32_t LaunchDataPage = 164;
            constexpr std::uint32_t XboxHardwareInfo = 322;
            constexpr std::uint32_t XboxHDKey = 323;
            constexpr std::uint32_t XboxKrnlVersion = 324;
            constexpr std::uint32_t XboxSignatureKey = 325;
            constexpr std::uint32_t XeImageFileName = 326;
            constexpr std::uint32_t XboxAlternateSignatureKeys = 354;
            constexpr std::uint32_t HalBootSMCVideoMode = 356;
            constexpr std::uint32_t IdexChannelObject = 357;
            constexpr std::uint32_t HalInitiateShutdown = 360;
        }

        struct HardwareInfo
        {
            std::uint32_t Flags;
            std::uint8_t GPURevision;
            std::uint8_t MCPRevision;
            std::uint8_t Reserved[2];
        };

        struct KernelVersion
        {
            std::uint16_t Major;
            std::uint16_t Minor;
            std::uint16_t Build;
            std::uint16_t QFE;
        };

        // KINTERRUPT, up to the fields the kernel sets.
        struct Interrupt
        {
            bjit::guest::Address ServiceRoutine;
            bjit::guest::Address ServiceContext;
            std::uint32_t BusInterruptLevel;
            std::uint32_t Irql;
            std::uint8_t Connected;
            std::uint8_t ShareVector;
            std::uint8_t Mode;
            std::uint8_t Padding13;
        };

        constexpr std::uint32_t s_KeySize = 16;
        constexpr std::uint32_t s_AlternateSignatureKeys = 16;
        constexpr std::uint32_t s_IDEChannelSize = 0x40;
        constexpr std::string_view s_ImageFileName = "\\Device\\CdRom0\\default.xbe";

        // AV values: the component pack, NTSC-M and 60 Hz, and the 480p mode flag.
        constexpr std::uint32_t s_AVPackHDTV = 0x00000004;
        constexpr std::uint32_t s_AVStandardNTSCM = 0x00000100;
        constexpr std::uint32_t s_AVRefresh60Hz = 0x00400000;
        constexpr std::uint32_t s_AVFlagWidescreen = 0x00010000;
        constexpr std::uint32_t s_AVFlagHDTV480p = 0x00080000;
        constexpr std::uint32_t s_QueryAVCapabilities = 6;
        // XC_AUDIO_FLAGS: the speakers in the low word, the digital output's encodings above.
        constexpr std::uint32_t s_AudioMono = 0x0001;
        constexpr std::uint32_t s_AudioSurround = 0x0002;
        constexpr std::uint32_t s_AudioDolbyDigital = 0x00010000;
        constexpr std::uint32_t s_SMCVideoModeHDTV = 1;

        // Interrupt vectors on the Xbox start above the processor's own, and the IRQL of a
        // bus level falls from PROFILE_LEVEL.
        constexpr std::uint32_t s_PrimaryVectorBase = 0x30;
        constexpr std::uint32_t s_ProfileLevel = 26;

        // Non-volatile settings, by index, and the EEPROM image's layout.
        namespace setting
        {
            constexpr std::uint32_t Language = 0x07;
            constexpr std::uint32_t VideoFlags = 0x08;
            constexpr std::uint32_t AudioFlags = 0x09;
            constexpr std::uint32_t DVDRegion = 0x12;
            constexpr std::uint32_t FactoryAVRegion = 0x103;
            constexpr std::uint32_t FactoryGameRegion = 0x104;
            constexpr std::uint32_t EEPROM = 0xFFFF;

            constexpr std::uint32_t EEPROMSize = 0x100;
            constexpr std::uint32_t EEPROMGameRegion = 0x2C;
            constexpr std::uint32_t EEPROMAVRegion = 0x58;
            constexpr std::uint32_t EEPROMLanguage = 0xE8;
            constexpr std::uint32_t EEPROMVideoFlags = 0xEC;
            constexpr std::uint32_t EEPROMAudioFlags = 0xF0;

            constexpr std::uint32_t English = 1;
            constexpr std::uint32_t NorthAmerica = 1;
            constexpr std::uint32_t TypeBinary = 3;
            constexpr std::uint32_t TypeDWORD = 4;
        }

        void storeIfGiven(bjit::guest::Address out, std::uint32_t value)
        {
            if (out != 0)
            {
                bjit::guest::Store(out, value);
            }
        }
    }

    void HalExports::initialize(KernelData& data)
    {
        m_HardwareInfo = data.allocate(sizeof(HardwareInfo), 4);
        bjit::guest::Store(m_HardwareInfo, HardwareInfo{ .Flags = 0, .GPURevision = 0xD3, .MCPRevision = 0xD4, .Reserved = {} });
        m_KernelVersion = data.allocate(sizeof(KernelVersion), 4);
        bjit::guest::Store(m_KernelVersion, KernelVersion{ 1, 0, 5838, 1 });

        const bjit::guest::Address name = data.allocate(static_cast<std::uint32_t>(s_ImageFileName.size() + 1), 1);
        std::memcpy(bjit::guest::ToPointer<char>(name), s_ImageFileName.data(), s_ImageFileName.size());
        bjit::guest::WriteMarks::Note(name, static_cast<std::uint32_t>(s_ImageFileName.size()));
        m_ImageFileName = data.allocate(sizeof(layout::ANSI_STRING), 4);
        bjit::guest::Store(m_ImageFileName, layout::ANSI_STRING{ static_cast<std::uint16_t>(s_ImageFileName.size()), static_cast<std::uint16_t>(s_ImageFileName.size() + 1), name });

        // No title launched this one, so there is no launch data.
        m_LaunchDataPage = data.allocate(4, 4);
        m_DiskCachePartitionCount = data.allocate(4, 4);
        bjit::guest::Store<std::uint32_t>(m_DiskCachePartitionCount, 3);
        m_BootVideoMode = data.allocate(4, 4);
        bjit::guest::Store(m_BootVideoMode, s_SMCVideoModeHDTV);
        m_IDEChannel = data.allocate(s_IDEChannelSize, 4);
        // The console's keys are secret; titles only feed them to the crypto exports, so
        // zero keys sign and verify consistently without them.
        m_HardDiskKey = data.allocate(s_KeySize, 4);
        m_SignatureKey = data.allocate(s_KeySize, 4);
        m_AlternateSignatureKeys = data.allocate(s_KeySize * s_AlternateSignatureKeys, 4);
    }

    std::uint32_t HalExports::videoFlags() const noexcept
    {
        return s_AVFlagHDTV480p | (m_Widescreen ? s_AVFlagWidescreen : 0);
    }

    std::uint32_t HalExports::audioFlags() const noexcept
    {
        switch (m_Speakers.load(std::memory_order_relaxed))
        {
        case SpeakerLayout::Mono:
            return s_AudioMono;
        case SpeakerLayout::Surround:
            return s_AudioSurround | s_AudioDolbyDigital;
        case SpeakerLayout::Stereo:
            break;
        }
        return 0;
    }

    // NTSTATUS ExQueryNonVolatileSetting(ULONG ValueIndex, PULONG Type, PVOID Value,
    //     ULONG ValueLength, PULONG ResultLength)
    std::uint32_t HalExports::querySetting(std::uint32_t index, bjit::guest::Address type, bjit::guest::Address value, std::uint32_t length, bjit::guest::Address resultLength) const
    {
        if (index == setting::EEPROM)
        {
            if (length < setting::EEPROMSize)
            {
                return status::BufferTooSmall;
            }
            std::memset(bjit::guest::ToPointer<void>(value), 0, setting::EEPROMSize);
            bjit::guest::WriteMarks::Note(value, setting::EEPROMSize);
            bjit::guest::Store(value + setting::EEPROMGameRegion, setting::NorthAmerica);
            bjit::guest::Store(value + setting::EEPROMAVRegion, s_AVRefresh60Hz | s_AVStandardNTSCM);
            bjit::guest::Store(value + setting::EEPROMLanguage, setting::English);
            bjit::guest::Store(value + setting::EEPROMVideoFlags, videoFlags());
            bjit::guest::Store(value + setting::EEPROMAudioFlags, audioFlags());
            storeIfGiven(type, setting::TypeBinary);
            storeIfGiven(resultLength, setting::EEPROMSize);
            return status::Success;
        }
        std::uint32_t result = 0;
        switch (index)
        {
        case setting::Language:
            result = setting::English;
            break;
        case setting::VideoFlags:
            result = videoFlags();
            break;
        case setting::AudioFlags:
            result = audioFlags();
            break;
        case setting::DVDRegion:
            result = 1;
            break;
        case setting::FactoryAVRegion:
            result = s_AVRefresh60Hz | s_AVStandardNTSCM;
            break;
        case setting::FactoryGameRegion:
            result = setting::NorthAmerica;
            break;
        default:
            // Time zone, parental control and the other user settings are zero: none set.
            if (index >= 0x200)
            {
                return status::InvalidParameter;
            }
            break;
        }
        if (length < 4)
        {
            return status::BufferTooSmall;
        }
        bjit::guest::Store(value, result);
        storeIfGiven(type, setting::TypeDWORD);
        storeIfGiven(resultLength, 4);
        return status::Success;
    }

    void HalExports::shutDown(bjit::guest::CallFrame& frame, std::string_view reason)
    {
        m_Log.write(LogCategory::Diagnostics, reason);
        m_Recompiler.RequestStop();
        frame.ExitThread();
    }

    void HalExports::bind(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        exports.bindData(ordinal::XboxHardwareInfo, m_HardwareInfo);
        exports.bindData(ordinal::XboxKrnlVersion, m_KernelVersion);
        exports.bindData(ordinal::XeImageFileName, m_ImageFileName);
        exports.bindData(ordinal::LaunchDataPage, m_LaunchDataPage);
        exports.bindData(ordinal::HalDiskCachePartitionCount, m_DiskCachePartitionCount);
        exports.bindData(ordinal::HalBootSMCVideoMode, m_BootVideoMode);
        exports.bindData(ordinal::IdexChannelObject, m_IDEChannel);
        exports.bindData(ordinal::XboxHDKey, m_HardDiskKey);
        exports.bindData(ordinal::XboxSignatureKey, m_SignatureKey);
        exports.bindData(ordinal::XboxAlternateSignatureKeys, m_AlternateSignatureKeys);

        // PVOID AvGetSavedDataAddress(void)
        exports.bind(ordinal::AvGetSavedDataAddress, CallingConvention::Stdcall, 0, [this](CallFrame& frame)
        {
            frame.SetResult(m_SavedDataAddress.load(std::memory_order_relaxed));
        });
        // VOID AvSetSavedDataAddress(PVOID Address)
        exports.bind(ordinal::AvSetSavedDataAddress, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            m_SavedDataAddress.store(frame.GetArgument(0), std::memory_order_relaxed);
        });
        // VOID AvSendTVEncoderOption(PVOID RegisterBase, ULONG Option, ULONG Param, PULONG Result)
        exports.bind(ordinal::AvSendTVEncoderOption, CallingConvention::Stdcall, 4, [this](CallFrame& frame)
        {
            const std::uint32_t option = frame.GetArgument(1);
            storeIfGiven(frame.GetArgument(3), option == s_QueryAVCapabilities ? s_AVRefresh60Hz | s_AVStandardNTSCM | s_AVPackHDTV | videoFlags() : 0);
        });
        // ULONG AvSetDisplayMode(PVOID RegisterBase, ULONG Step, ULONG Mode, ULONG Format,
        //     ULONG Pitch, ULONG FrameBuffer): programs the encoder, which the presenting
        //     library owns instead.
        exports.bind(ordinal::AvSetDisplayMode, CallingConvention::Stdcall, 6, [](CallFrame& frame)
        {
            frame.SetResult(0);
        });

        exports.bind(ordinal::ExQueryNonVolatileSetting, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            frame.SetResult(querySetting(frame.GetArgument(0), frame.GetArgument(1), frame.GetArgument(2), frame.GetArgument(3), frame.GetArgument(4)));
        });

        // ULONG HalGetInterruptVector(ULONG BusInterruptLevel, PKIRQL Irql)
        exports.bind(ordinal::HalGetInterruptVector, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            const std::uint32_t level = frame.GetArgument(0);
            if (const bjit::guest::Address irql = frame.GetArgument(1))
            {
                bjit::guest::Store(irql, static_cast<std::uint8_t>(s_ProfileLevel - level));
            }
            frame.SetResult(level + s_PrimaryVectorBase);
        });
        // VOID KeInitializeInterrupt(PKINTERRUPT Interrupt, PKSERVICE_ROUTINE ServiceRoutine,
        //     PVOID ServiceContext, ULONG Vector, KIRQL Irql, KINTERRUPT_MODE InterruptMode,
        //     BOOLEAN ShareVector)
        exports.bind(ordinal::KeInitializeInterrupt, CallingConvention::Stdcall, 7, [](CallFrame& frame)
        {
            bjit::guest::Store(frame.GetArgument(0), Interrupt{
                                                         .ServiceRoutine = frame.GetArgument(1),
                                                         .ServiceContext = frame.GetArgument(2),
                                                         .BusInterruptLevel = frame.GetArgument(3) - s_PrimaryVectorBase,
                                                         .Irql = frame.GetArgument(4) & 0xFF,
                                                         .Connected = 0,
                                                         .ShareVector = static_cast<std::uint8_t>(frame.GetArgument(6)),
                                                         .Mode = static_cast<std::uint8_t>(frame.GetArgument(5)),
                                                         .Padding13 = 0,
                                                     });
        });
        // Interrupts come from devices whose drivers the title's replaced libraries own, so
        // connected service routines are recorded and never called.
        // BOOLEAN KeConnectInterrupt(PKINTERRUPT Interrupt)
        exports.bind(ordinal::KeConnectInterrupt, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            const bjit::guest::Address connected = frame.GetArgument(0) + static_cast<bjit::guest::Address>(offsetof(Interrupt, Connected));
            const bool wasConnected = bjit::guest::Load<std::uint8_t>(connected) != 0;
            bjit::guest::Store<std::uint8_t>(connected, 1);
            frame.SetResult(wasConnected ? 0 : 1);
        });
        // BOOLEAN KeDisconnectInterrupt(PKINTERRUPT Interrupt)
        exports.bind(ordinal::KeDisconnectInterrupt, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            const bjit::guest::Address connected = frame.GetArgument(0) + static_cast<bjit::guest::Address>(offsetof(Interrupt, Connected));
            const bool wasConnected = bjit::guest::Load<std::uint8_t>(connected) != 0;
            bjit::guest::Store<std::uint8_t>(connected, 0);
            frame.SetResult(wasConnected ? 1 : 0);
        });
        // BOOLEAN KeSynchronizeExecution(PKINTERRUPT Interrupt, PKSYNCHRONIZE_ROUTINE
        //     SynchronizeRoutine, PVOID SynchronizeContext)
        exports.bind(ordinal::KeSynchronizeExecution, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            KernelThread& thread = *m_Threads.current();
            const auto irql = static_cast<std::uint8_t>(bjit::guest::Load<std::uint32_t>(frame.GetArgument(0) + static_cast<bjit::guest::Address>(offsetof(Interrupt, Irql))));
            const std::uint8_t previous = m_Threads.raiseIRQL(thread, irql);
            const std::uint32_t context = frame.GetArgument(2);
            const bjit::guest::CallResult result = frame.Call(frame.GetArgument(1), std::span(&context, 1));
            if (result.Status != bjit::guest::CallStatus::Returned)
            {
                return;
            }
            m_Threads.lowerIRQL(thread, previous);
            frame.SetResult(result.EAX & 0xFF);
        });

        // VOID HalReadWritePCISpace(ULONG BusNumber, ULONG SlotNumber, ULONG RegisterNumber,
        //     PVOID Buffer, ULONG Length, BOOLEAN WritePCISpace): no device answers.
        exports.bind(ordinal::HalReadWritePCISpace, CallingConvention::Stdcall, 6, [](CallFrame& frame)
        {
            if ((frame.GetArgument(5) & 0xFF) == 0 && frame.GetArgument(3) != 0)
            {
                std::memset(bjit::guest::ToPointer<void>(frame.GetArgument(3)), 0, frame.GetArgument(4));
                bjit::guest::WriteMarks::Note(frame.GetArgument(3), frame.GetArgument(4));
            }
        });
        // VOID HalRegisterShutdownNotification(PHAL_SHUTDOWN_REGISTRATION, BOOLEAN Register):
        // the title ends without running them, as the host closes it.
        exports.bind(ordinal::HalRegisterShutdownNotification, CallingConvention::Stdcall, 2, [](CallFrame&)
        {
        });
        // VOID HalReturnToFirmware(FIRMWARE_REENTRY Routine)
        exports.bind(ordinal::HalReturnToFirmware, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            shutDown(frame, std::format("The title returned to the firmware ({})", frame.GetArgument(0)));
        });
        // VOID HalInitiateShutdown(void)
        exports.bind(ordinal::HalInitiateShutdown, CallingConvention::Stdcall, 0, [this](CallFrame& frame)
        {
            shutDown(frame, "The title shut the console down");
        });
        // VOID KeBugCheck(ULONG BugCheckCode)
        exports.bind(ordinal::KeBugCheck, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            shutDown(frame, std::format("KeBugCheck({:#010x})", frame.GetArgument(0)));
        });

        // VOID KeQuerySystemTime(PLARGE_INTEGER CurrentTime)
        exports.bind(ordinal::KeQuerySystemTime, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            bjit::guest::Store(frame.GetArgument(0), clock::systemTime());
        });
        // VOID KeStallExecutionProcessor(ULONG MicroSeconds): a busy wait, for short and
        // precise delays.
        exports.bind(ordinal::KeStallExecutionProcessor, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(frame.GetArgument(0));
            while (std::chrono::steady_clock::now() < until)
            {
                std::this_thread::yield();
            }
        });
    }
}
