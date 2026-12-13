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
        /// The ordinals of the exports the HAL binds, each named after its export.
        namespace ordinal
        {
            constexpr std::uint32_t AvGetSavedDataAddress = 1;            ///< Returns the address AvSetSavedDataAddress saved.
            constexpr std::uint32_t AvSendTVEncoderOption = 2;            ///< Sets or queries a TV encoder option.
            constexpr std::uint32_t AvSetDisplayMode = 3;                 ///< Programs the video encoder.
            constexpr std::uint32_t AvSetSavedDataAddress = 4;            ///< Saves an address across a title change.
            constexpr std::uint32_t ExQueryNonVolatileSetting = 24;       ///< Reads a non-volatile setting.
            constexpr std::uint32_t HalDiskCachePartitionCount = 40;      ///< Data: the disk cache partitions.
            constexpr std::uint32_t HalGetInterruptVector = 44;           ///< Maps a bus interrupt level to a vector and IRQL.
            constexpr std::uint32_t HalReadWritePCISpace = 46;            ///< Reads or writes PCI configuration space.
            constexpr std::uint32_t HalRegisterShutdownNotification = 47; ///< Registers a shutdown notification.
            constexpr std::uint32_t HalReturnToFirmware = 49;             ///< Leaves the title for the firmware.
            constexpr std::uint32_t KeBugCheck = 95;                      ///< Stops the system on a fatal error.
            constexpr std::uint32_t KeConnectInterrupt = 98;              ///< Connects an interrupt object.
            constexpr std::uint32_t KeDisconnectInterrupt = 100;          ///< Disconnects an interrupt object.
            constexpr std::uint32_t KeInitializeInterrupt = 109;          ///< Initializes an interrupt object.
            constexpr std::uint32_t KeQuerySystemTime = 128;              ///< Reads the system time.
            constexpr std::uint32_t KeStallExecutionProcessor = 151;      ///< Busy-waits for microseconds.
            constexpr std::uint32_t KeSynchronizeExecution = 153;         ///< Runs a routine at an interrupt's IRQL.
            constexpr std::uint32_t LaunchDataPage = 164;                 ///< Data: the launch data page pointer.
            constexpr std::uint32_t XboxHardwareInfo = 322;               ///< Data: the hardware's flags and revisions.
            constexpr std::uint32_t XboxHDKey = 323;                      ///< Data: the hard disk key.
            constexpr std::uint32_t XboxKrnlVersion = 324;                ///< Data: the kernel's version.
            constexpr std::uint32_t XboxSignatureKey = 325;               ///< Data: the signature key.
            constexpr std::uint32_t XeImageFileName = 326;                ///< Data: the running image's path.
            constexpr std::uint32_t XboxAlternateSignatureKeys = 354;     ///< Data: the alternate signature keys.
            constexpr std::uint32_t HalBootSMCVideoMode = 356;            ///< Data: the video mode the SMC booted in.
            constexpr std::uint32_t IdexChannelObject = 357;              ///< Data: the IDE channel object.
            constexpr std::uint32_t HalInitiateShutdown = 360;            ///< Shuts the console down.
        }

        /// XBOX_HARDWARE_INFO, the XboxHardwareInfo data export.
        struct HardwareInfo
        {
            std::uint32_t Flags;      ///< The hardware's flags; none set.
            std::uint8_t GPURevision; ///< The GPU's revision.
            std::uint8_t MCPRevision; ///< The MCP's revision.
            std::uint8_t Reserved[2]; ///< Unused.
        };

        /// XBOX_KRNL_VERSION, the XboxKrnlVersion data export.
        struct KernelVersion
        {
            std::uint16_t Major; ///< The major version.
            std::uint16_t Minor; ///< The minor version.
            std::uint16_t Build; ///< The build.
            std::uint16_t QFE;   ///< The fix number.
        };

        /// KINTERRUPT, up to the fields the kernel sets.
        struct Interrupt
        {
            bjit::guest::Address ServiceRoutine; ///< The routine the interrupt would call.
            bjit::guest::Address ServiceContext; ///< The routine's argument.
            std::uint32_t BusInterruptLevel;     ///< The bus level, from the vector.
            std::uint32_t Irql;                  ///< The IRQL the routine runs at.
            std::uint8_t Connected;              ///< Whether KeConnectInterrupt connected it.
            std::uint8_t ShareVector;            ///< Whether the vector is shared.
            std::uint8_t Mode;                   ///< KINTERRUPT_MODE: level-sensitive or latched.
            std::uint8_t Padding13;              ///< Padding, at 0x13.
        };

        constexpr std::uint32_t KeySize = 16;                ///< The bytes of each key.
        constexpr std::uint32_t AlternateSignatureKeys = 16; ///< The alternate signature keys.
        constexpr std::uint32_t IDEChannelSize = 0x40;       ///< The bytes set aside for IdexChannelObject.
        /// The path XeImageFileName reports: titles run from the disc.
        constexpr std::string_view ImageFileName = "\\Device\\CdRom0\\default.xbe";

        constexpr std::uint32_t AVPackHDTV = 0x00000004;       ///< The AV pack: component (HDTV).
        constexpr std::uint32_t AVStandardNTSCM = 0x00000100;  ///< The TV standard: NTSC-M.
        constexpr std::uint32_t AVRefresh60Hz = 0x00400000;    ///< The refresh rate: 60 Hz.
        constexpr std::uint32_t AVFlagWidescreen = 0x00010000; ///< The video flag for widescreen.
        constexpr std::uint32_t AVFlagHDTV480P = 0x00080000;   ///< The video flag that enables 480p.
        constexpr std::uint32_t QueryAVCapabilities = 6;       ///< AvSendTVEncoderOption's option that queries the AV capabilities.
        /// XC_AUDIO_FLAGS for one speaker; the speakers are in the low word, the digital
        /// output's encodings above.
        constexpr std::uint32_t AudioMono = 0x0001;
        constexpr std::uint32_t AudioSurround = 0x0002;         ///< XC_AUDIO_FLAGS for surround speakers.
        constexpr std::uint32_t AudioDolbyDigital = 0x00010000; ///< XC_AUDIO_FLAGS for Dolby Digital output.
        constexpr std::uint32_t SMCVideoModeHDTV = 1;           ///< The SMC's video mode for an HDTV pack.

        /// The vector of bus level 0: interrupt vectors on the Xbox start above the processor's
        /// own.
        constexpr std::uint32_t PrimaryVectorBase = 0x30;
        /// PROFILE_LEVEL, the IRQL a bus level's IRQL falls from: level n runs at 26 - n.
        constexpr std::uint32_t ProfileLevel = 26;

        /// Non-volatile settings, by index, the EEPROM image's layout, and the values the
        /// kernel reports.
        namespace setting
        {
            constexpr std::uint32_t Language = 0x07;           ///< The language.
            constexpr std::uint32_t VideoFlags = 0x08;         ///< The video settings, XC_VIDEO_FLAGS.
            constexpr std::uint32_t AudioFlags = 0x09;         ///< The audio settings, XC_AUDIO_FLAGS.
            constexpr std::uint32_t DVDRegion = 0x12;          ///< The DVD region.
            constexpr std::uint32_t FactoryAVRegion = 0x103;   ///< The AV region set at the factory.
            constexpr std::uint32_t FactoryGameRegion = 0x104; ///< The game region set at the factory.
            constexpr std::uint32_t EEPROM = 0xFFFF;           ///< The whole EEPROM image.

            constexpr std::uint32_t EEPROMSize = 0x100;      ///< The bytes of the EEPROM image.
            constexpr std::uint32_t EEPROMGameRegion = 0x2C; ///< The game region's offset in the image.
            constexpr std::uint32_t EEPROMAVRegion = 0x58;   ///< The AV region's offset in the image.
            constexpr std::uint32_t EEPROMLanguage = 0xE8;   ///< The language's offset in the image.
            constexpr std::uint32_t EEPROMVideoFlags = 0xEC; ///< The video settings' offset in the image.
            constexpr std::uint32_t EEPROMAudioFlags = 0xF0; ///< The audio settings' offset in the image.

            constexpr std::uint32_t English = 1;      ///< The language value for English.
            constexpr std::uint32_t NorthAmerica = 1; ///< The game region value for North America.
            constexpr std::uint32_t TypeBinary = 3;   ///< REG_BINARY: the value is bytes.
            constexpr std::uint32_t TypeDWORD = 4;    ///< REG_DWORD: the value is a 32-bit number.
        }

        /// Stores a value where the title asked for one.
        ///
        /// @param out Where to store it, or 0 for nowhere.
        /// @param value The value.
        void StoreIfGiven(bjit::guest::Address out, std::uint32_t value)
        {
            if (out != 0)
            {
                bjit::guest::Store(out, value);
            }
        }
    }

    void HalExports::Initialize(KernelData& data)
    {
        hardwareInfo = data.Allocate(sizeof(HardwareInfo), 4);
        bjit::guest::Store(hardwareInfo, HardwareInfo{ .Flags = 0, .GPURevision = 0xD3, .MCPRevision = 0xD4, .Reserved = {} });
        kernelVersion = data.Allocate(sizeof(KernelVersion), 4);
        bjit::guest::Store(kernelVersion, KernelVersion{ 1, 0, 5838, 1 });

        const bjit::guest::Address name = data.Allocate(static_cast<std::uint32_t>(ImageFileName.size() + 1), 1);
        std::memcpy(bjit::guest::ToPointer<char>(name), ImageFileName.data(), ImageFileName.size());
        bjit::guest::WriteMarks::Note(name, static_cast<std::uint32_t>(ImageFileName.size()));
        imageFileName = data.Allocate(sizeof(layout::ANSI_STRING), 4);
        bjit::guest::Store(imageFileName, layout::ANSI_STRING{ static_cast<std::uint16_t>(ImageFileName.size()), static_cast<std::uint16_t>(ImageFileName.size() + 1), name });

        // No title launched this one, so there is no launch data.
        launchDataPage = data.Allocate(4, 4);
        diskCachePartitionCount = data.Allocate(4, 4);
        bjit::guest::Store<std::uint32_t>(diskCachePartitionCount, 3);
        bootVideoMode = data.Allocate(4, 4);
        bjit::guest::Store(bootVideoMode, SMCVideoModeHDTV);
        ideChannel = data.Allocate(IDEChannelSize, 4);
        hardDiskKey = data.Allocate(KeySize, 4);
        signatureKey = data.Allocate(KeySize, 4);
        alternateSignatureKeys = data.Allocate(KeySize * AlternateSignatureKeys, 4);
    }

    std::uint32_t HalExports::GetVideoFlags() const noexcept
    {
        return AVFlagHDTV480P | (widescreen ? AVFlagWidescreen : 0);
    }

    std::uint32_t HalExports::GetAudioFlags() const noexcept
    {
        switch (speakers.load(std::memory_order_relaxed))
        {
        case SpeakerLayout::Mono:
            return AudioMono;
        case SpeakerLayout::Surround:
            return AudioSurround | AudioDolbyDigital;
        case SpeakerLayout::Stereo:
            break;
        }
        return 0;
    }

    std::uint32_t HalExports::QuerySetting(std::uint32_t index, bjit::guest::Address type, bjit::guest::Address value, std::uint32_t length, bjit::guest::Address resultLength) const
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
            bjit::guest::Store(value + setting::EEPROMAVRegion, AVRefresh60Hz | AVStandardNTSCM);
            bjit::guest::Store(value + setting::EEPROMLanguage, setting::English);
            bjit::guest::Store(value + setting::EEPROMVideoFlags, GetVideoFlags());
            bjit::guest::Store(value + setting::EEPROMAudioFlags, GetAudioFlags());
            StoreIfGiven(type, setting::TypeBinary);
            StoreIfGiven(resultLength, setting::EEPROMSize);
            return status::Success;
        }
        std::uint32_t result = 0;
        switch (index)
        {
        case setting::Language:
            result = setting::English;
            break;
        case setting::VideoFlags:
            result = GetVideoFlags();
            break;
        case setting::AudioFlags:
            result = GetAudioFlags();
            break;
        case setting::DVDRegion:
            result = 1;
            break;
        case setting::FactoryAVRegion:
            result = AVRefresh60Hz | AVStandardNTSCM;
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
        StoreIfGiven(type, setting::TypeDWORD);
        StoreIfGiven(resultLength, 4);
        return status::Success;
    }

    void HalExports::ShutDown(bjit::guest::CallFrame& frame, std::string_view reason)
    {
        log.Write(LogCategory::Diagnostics, reason);
        machine.RequestStop();
        frame.ExitThread();
    }

    void HalExports::Bind(ExportTable& exports)
    {
        using bjit::guest::CallFrame;
        using bjit::guest::CallingConvention;

        exports.BindData(ordinal::XboxHardwareInfo, hardwareInfo);
        exports.BindData(ordinal::XboxKrnlVersion, kernelVersion);
        exports.BindData(ordinal::XeImageFileName, imageFileName);
        exports.BindData(ordinal::LaunchDataPage, launchDataPage);
        exports.BindData(ordinal::HalDiskCachePartitionCount, diskCachePartitionCount);
        exports.BindData(ordinal::HalBootSMCVideoMode, bootVideoMode);
        exports.BindData(ordinal::IdexChannelObject, ideChannel);
        exports.BindData(ordinal::XboxHDKey, hardDiskKey);
        exports.BindData(ordinal::XboxSignatureKey, signatureKey);
        exports.BindData(ordinal::XboxAlternateSignatureKeys, alternateSignatureKeys);

        // PVOID AvGetSavedDataAddress(void)
        exports.Bind(ordinal::AvGetSavedDataAddress, CallingConvention::Stdcall, 0, [this](CallFrame& frame)
        {
            frame.SetResult(savedDataAddress.load(std::memory_order_relaxed));
        });
        // VOID AvSetSavedDataAddress(PVOID Address)
        exports.Bind(ordinal::AvSetSavedDataAddress, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            savedDataAddress.store(frame.GetArgument(0), std::memory_order_relaxed);
        });
        // VOID AvSendTVEncoderOption(PVOID RegisterBase, ULONG Option, ULONG Param, PULONG Result)
        exports.Bind(ordinal::AvSendTVEncoderOption, CallingConvention::Stdcall, 4, [this](CallFrame& frame)
        {
            const std::uint32_t option = frame.GetArgument(1);
            StoreIfGiven(frame.GetArgument(3), option == QueryAVCapabilities ? AVRefresh60Hz | AVStandardNTSCM | AVPackHDTV | GetVideoFlags() : 0);
        });
        // ULONG AvSetDisplayMode(PVOID RegisterBase, ULONG Step, ULONG Mode, ULONG Format,
        //     ULONG Pitch, ULONG FrameBuffer): programs the encoder, which the presenting
        //     library owns instead.
        exports.Bind(ordinal::AvSetDisplayMode, CallingConvention::Stdcall, 6, [](CallFrame& frame)
        {
            frame.SetResult(0);
        });

        exports.Bind(ordinal::ExQueryNonVolatileSetting, CallingConvention::Stdcall, 5, [this](CallFrame& frame)
        {
            frame.SetResult(QuerySetting(frame.GetArgument(0), frame.GetArgument(1), frame.GetArgument(2), frame.GetArgument(3), frame.GetArgument(4)));
        });

        // ULONG HalGetInterruptVector(ULONG BusInterruptLevel, PKIRQL Irql)
        exports.Bind(ordinal::HalGetInterruptVector, CallingConvention::Stdcall, 2, [](CallFrame& frame)
        {
            const std::uint32_t level = frame.GetArgument(0);
            if (const bjit::guest::Address irql = frame.GetArgument(1))
            {
                bjit::guest::Store(irql, static_cast<std::uint8_t>(ProfileLevel - level));
            }
            frame.SetResult(level + PrimaryVectorBase);
        });
        // VOID KeInitializeInterrupt(PKINTERRUPT Interrupt, PKSERVICE_ROUTINE ServiceRoutine,
        //     PVOID ServiceContext, ULONG Vector, KIRQL Irql, KINTERRUPT_MODE InterruptMode,
        //     BOOLEAN ShareVector)
        exports.Bind(ordinal::KeInitializeInterrupt, CallingConvention::Stdcall, 7, [](CallFrame& frame)
        {
            bjit::guest::Store(frame.GetArgument(0), Interrupt{
                                                         .ServiceRoutine = frame.GetArgument(1),
                                                         .ServiceContext = frame.GetArgument(2),
                                                         .BusInterruptLevel = frame.GetArgument(3) - PrimaryVectorBase,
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
        exports.Bind(ordinal::KeConnectInterrupt, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            const bjit::guest::Address connected = frame.GetArgument(0) + static_cast<bjit::guest::Address>(offsetof(Interrupt, Connected));
            const bool wasConnected = bjit::guest::Load<std::uint8_t>(connected) != 0;
            bjit::guest::Store<std::uint8_t>(connected, 1);
            frame.SetResult(wasConnected ? 0 : 1);
        });
        // BOOLEAN KeDisconnectInterrupt(PKINTERRUPT Interrupt)
        exports.Bind(ordinal::KeDisconnectInterrupt, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            const bjit::guest::Address connected = frame.GetArgument(0) + static_cast<bjit::guest::Address>(offsetof(Interrupt, Connected));
            const bool wasConnected = bjit::guest::Load<std::uint8_t>(connected) != 0;
            bjit::guest::Store<std::uint8_t>(connected, 0);
            frame.SetResult(wasConnected ? 1 : 0);
        });
        // BOOLEAN KeSynchronizeExecution(PKINTERRUPT Interrupt, PKSYNCHRONIZE_ROUTINE
        //     SynchronizeRoutine, PVOID SynchronizeContext)
        exports.Bind(ordinal::KeSynchronizeExecution, CallingConvention::Stdcall, 3, [this](CallFrame& frame)
        {
            KernelThread& thread = *threads.GetCurrent();
            const auto irql = static_cast<std::uint8_t>(bjit::guest::Load<std::uint32_t>(frame.GetArgument(0) + static_cast<bjit::guest::Address>(offsetof(Interrupt, Irql))));
            const std::uint8_t previous = threads.RaiseIRQL(thread, irql);
            const std::uint32_t context = frame.GetArgument(2);
            const bjit::guest::CallResult result = frame.Call(frame.GetArgument(1), std::span(&context, 1));
            if (result.Status != bjit::guest::CallStatus::Returned)
            {
                return;
            }
            threads.LowerIRQL(thread, previous);
            frame.SetResult(result.EAX & 0xFF);
        });

        // VOID HalReadWritePCISpace(ULONG BusNumber, ULONG SlotNumber, ULONG RegisterNumber,
        //     PVOID Buffer, ULONG Length, BOOLEAN WritePCISpace): no device answers.
        exports.Bind(ordinal::HalReadWritePCISpace, CallingConvention::Stdcall, 6, [](CallFrame& frame)
        {
            if ((frame.GetArgument(5) & 0xFF) == 0 && frame.GetArgument(3) != 0)
            {
                std::memset(bjit::guest::ToPointer<void>(frame.GetArgument(3)), 0, frame.GetArgument(4));
                bjit::guest::WriteMarks::Note(frame.GetArgument(3), frame.GetArgument(4));
            }
        });
        // VOID HalRegisterShutdownNotification(PHAL_SHUTDOWN_REGISTRATION, BOOLEAN Register):
        // the title ends without running them, as the host closes it.
        exports.Bind(ordinal::HalRegisterShutdownNotification, CallingConvention::Stdcall, 2, [](CallFrame&)
        {
        });
        // VOID HalReturnToFirmware(FIRMWARE_REENTRY Routine)
        exports.Bind(ordinal::HalReturnToFirmware, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            ShutDown(frame, std::format("The title returned to the firmware ({})", frame.GetArgument(0)));
        });
        // VOID HalInitiateShutdown(void)
        exports.Bind(ordinal::HalInitiateShutdown, CallingConvention::Stdcall, 0, [this](CallFrame& frame)
        {
            ShutDown(frame, "The title shut the console down");
        });
        // VOID KeBugCheck(ULONG BugCheckCode)
        exports.Bind(ordinal::KeBugCheck, CallingConvention::Stdcall, 1, [this](CallFrame& frame)
        {
            ShutDown(frame, std::format("KeBugCheck({:#010x})", frame.GetArgument(0)));
        });

        // VOID KeQuerySystemTime(PLARGE_INTEGER CurrentTime)
        exports.Bind(ordinal::KeQuerySystemTime, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            bjit::guest::Store(frame.GetArgument(0), clock::GetSystemTime());
        });
        // VOID KeStallExecutionProcessor(ULONG MicroSeconds): a busy wait, for short and
        // precise delays.
        exports.Bind(ordinal::KeStallExecutionProcessor, CallingConvention::Stdcall, 1, [](CallFrame& frame)
        {
            const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(frame.GetArgument(0));
            while (std::chrono::steady_clock::now() < until)
            {
                std::this_thread::yield();
            }
        });
    }
}
