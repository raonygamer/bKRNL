#pragma once

#include "Log.hpp"
#include "exports/ExportTable.hpp"
#include "memory/KernelData.hpp"
#include "threads/ThreadManager.hpp"

#include <bkrnl/Kernel.hpp>

#include <bjit/guest/Machine.hpp>

#include <atomic>

namespace bkrnl
{
    /// The console's user settings the title reads, from KernelOptions.
    struct SystemSettings
    {
        bool Widescreen;        ///< Whether the video settings ask for widescreen.
        SpeakerLayout Speakers; ///< The audio settings' speakers.
    };

    /// The hardware abstraction layer and the system's data exports: the console's identity,
    /// AV and interrupt setup, shutdown, non-volatile settings and timing.
    ///
    /// Bound devices are those the title reaches through the kernel; the GPU and audio
    /// hardware stay with the libraries that replace the title's own drivers.
    class HalExports
    {
    public:
        /// Makes the exports, with no data laid out yet: see Initialize.
        ///
        /// @param guestMachine The machine, which shutdowns stop; it must outlive the exports.
        /// @param threadManager The threads, whose IRQL KeSynchronizeExecution raises; it must
        ///        outlive the exports.
        /// @param logSink Where shutdowns are told of, which must outlive the exports.
        /// @param settings The user settings the title reads.
        HalExports(bjit::guest::Machine& guestMachine, ThreadManager& threadManager, const Log& logSink, SystemSettings settings) noexcept :
            machine(guestMachine),
            threads(threadManager),
            log(logSink),
            widescreen(settings.Widescreen),
            speakers(settings.Speakers)
        {
        }

        /// Changes the speakers the audio settings report from then on.
        ///
        /// @param layout The speakers.
        /// @note Any thread may call it while the title runs.
        void SetSpeakers(SpeakerLayout layout) noexcept
        {
            speakers.store(layout, std::memory_order_relaxed);
        }

        /// Lays out the data exports in kernel data: XboxHardwareInfo, XboxKrnlVersion
        /// 1.0.5838.1, XeImageFileName, an empty LaunchDataPage, three disk cache partitions,
        /// an HDTV boot video mode, an IDE channel object and zeroed keys.
        ///
        /// @param data The kernel data to lay them out in.
        /// @note The console's keys are secret; titles only feed them to the crypto exports,
        ///       so zero keys sign and verify consistently without them.
        void Initialize(KernelData& data);
        /// Binds the data exports Initialize laid out, and the Av, Hal, Ke and
        /// ExQueryNonVolatileSetting exports.
        ///
        /// @param exports The table to bind them in.
        /// @note Call after Initialize.
        void Bind(ExportTable& exports);

    private:
        /// @return The XC_VIDEO_FLAGS the video settings report: 480p, and widescreen where set.
        std::uint32_t GetVideoFlags() const noexcept;
        /// @return The XC_AUDIO_FLAGS the audio settings report, for the current speakers.
        std::uint32_t GetAudioFlags() const noexcept;
        /// Answers ExQueryNonVolatileSetting(ULONG ValueIndex, PULONG Type, PVOID Value,
        /// ULONG ValueLength, PULONG ResultLength): an NTSC-M North American console in
        /// English, with the AV settings, and every other user setting below 0x200 zero.
        ///
        /// @param index The setting's index, or setting::EEPROM for the whole EEPROM image.
        /// @param type Where to store the value's type, binary or DWORD, or 0.
        /// @param value Where to store the value.
        /// @param length The bytes at @p value.
        /// @param resultLength Where to store the value's bytes, or 0.
        /// @return The NTSTATUS: BufferTooSmall when @p length cannot hold the value,
        ///         InvalidParameter for an index from 0x200 on.
        std::uint32_t QuerySetting(std::uint32_t index, bjit::guest::Address type, bjit::guest::Address value, std::uint32_t length, bjit::guest::Address resultLength) const;
        /// Ends the title, as returning to the dashboard or a fatal error does: tells of it,
        /// requests the machine's stop and exits the calling thread.
        ///
        /// @param frame The export's frame, whose thread exits.
        /// @param reason Why, for the diagnostics log.
        void ShutDown(bjit::guest::CallFrame& frame, std::string_view reason);

        bjit::guest::Machine& machine;       ///< The machine, which shutdowns stop.
        ThreadManager& threads;              ///< The threads, whose IRQL KeSynchronizeExecution raises.
        const Log& log;                      ///< Where shutdowns are told of.
        const bool widescreen;               ///< Whether the video settings ask for widescreen.
        std::atomic<SpeakerLayout> speakers; ///< The audio settings' speakers.
        /// What AvSetSavedDataAddress last stored, for AvGetSavedDataAddress.
        std::atomic<bjit::guest::Address> savedDataAddress = 0;

        bjit::guest::Address hardwareInfo = 0;            ///< XboxHardwareInfo.
        bjit::guest::Address kernelVersion = 0;           ///< XboxKrnlVersion.
        bjit::guest::Address imageFileName = 0;           ///< XeImageFileName, an ANSI_STRING.
        bjit::guest::Address launchDataPage = 0;          ///< LaunchDataPage: a pointer, 0 for no launch data.
        bjit::guest::Address diskCachePartitionCount = 0; ///< HalDiskCachePartitionCount.
        bjit::guest::Address bootVideoMode = 0;           ///< HalBootSMCVideoMode.
        bjit::guest::Address ideChannel = 0;              ///< IdexChannelObject, zeroed.
        bjit::guest::Address hardDiskKey = 0;             ///< XboxHDKey, zeroed.
        bjit::guest::Address signatureKey = 0;            ///< XboxSignatureKey, zeroed.
        bjit::guest::Address alternateSignatureKeys = 0;  ///< XboxAlternateSignatureKeys, zeroed.
    };
}
