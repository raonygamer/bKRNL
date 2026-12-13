#include "image/SectionExports.hpp"

#include "Status.hpp"

#include <cstddef>

namespace bkrnl
{
    namespace
    {
        /// The export ordinals of the functions bound here, by the kernel's names for them.
        namespace ordinal
        {
            constexpr std::uint32_t XeLoadSection = 327;   ///< XeLoadSection's export ordinal.
            constexpr std::uint32_t XeUnloadSection = 328; ///< XeUnloadSection's export ordinal.
        }

        /// XBE_SECTION_HEADER, as the title sees it in its mapped headers.
        struct SectionHeader
        {
            std::uint32_t Flags;                 ///< The section's flags.
            bjit::guest::Address VirtualAddress; ///< Where the section is loaded.
            std::uint32_t VirtualSize;           ///< Its size in memory.
            std::uint32_t FileAddress;           ///< Where it is in the image file.
            std::uint32_t FileSize;              ///< Its size in the file.
            bjit::guest::Address SectionName;    ///< Its name, terminated.
            std::uint32_t SectionReferenceCount; ///< The loads not yet unloaded.
            /// The users of the page the section starts in, a 16-bit count shared with the
            /// section before it, or 0.
            bjit::guest::Address HeadReferenceCount;
            /// The users of the page the section ends in, a 16-bit count shared with the
            /// section after it, or 0.
            bjit::guest::Address TailReferenceCount;
            std::uint8_t SHA1Digest[20]; ///< Digest of the section contents.
        };

        static_assert(sizeof(SectionHeader) == 0x38);

        /// The offset of the image header's field that points at the section headers.
        ///
        /// @note 0x120 in the XBE image header, as it is mapped at the image's base address.
        constexpr bjit::guest::Address SectionHeadersField = 0x120;

        /// @param header A section header's guest address.
        /// @return The guest address of its SectionReferenceCount.
        bjit::guest::Address ReferenceCountOf(bjit::guest::Address header)
        {
            return header + static_cast<bjit::guest::Address>(offsetof(SectionHeader, SectionReferenceCount));
        }

        /// Counts a user more or fewer of a page shared with a neighbouring section; such
        /// pages count their users separately.
        ///
        /// @param counter The page's 16-bit count, or 0 for none.
        /// @param change The users added, or taken away where negative.
        void AdjustPageCount(bjit::guest::Address counter, std::int16_t change)
        {
            if (counter != 0)
            {
                bjit::guest::Store(counter, static_cast<std::uint16_t>(bjit::guest::Load<std::uint16_t>(counter) + change));
            }
        }
    }

    std::optional<std::size_t> SectionExports::IndexOf(bjit::guest::Address header) const
    {
        const bjit::xbe::File& image = *machine.GetExecutable();
        const auto first = bjit::guest::Load<bjit::guest::Address>(image.GetBaseAddress() + SectionHeadersField);
        if (header < first || (header - first) % sizeof(SectionHeader) != 0)
        {
            return std::nullopt;
        }
        const std::size_t index = (header - first) / sizeof(SectionHeader);
        return index < image.GetSections().size() ? std::optional(index) : std::nullopt;
    }

    void SectionExports::Initialize()
    {
        const bjit::xbe::File& image = *machine.GetExecutable();
        const auto first = bjit::guest::Load<bjit::guest::Address>(image.GetBaseAddress() + SectionHeadersField);
        for (std::size_t index = 0; index < image.GetSections().size(); index++)
        {
            const bjit::guest::Address header = first + static_cast<bjit::guest::Address>(index * sizeof(SectionHeader));
            if (machine.IsSectionLoaded(index) && bjit::guest::Load<std::uint32_t>(ReferenceCountOf(header)) == 0)
            {
                const auto fields = bjit::guest::Load<SectionHeader>(header);
                AdjustPageCount(fields.HeadReferenceCount, 1);
                AdjustPageCount(fields.TailReferenceCount, 1);
                bjit::guest::Store<std::uint32_t>(ReferenceCountOf(header), 1);
            }
        }
    }

    std::uint32_t SectionExports::Load(bjit::guest::Address header)
    {
        const auto index = IndexOf(header);
        if (!index)
        {
            return status::InvalidParameter;
        }
        std::scoped_lock lock(mutex);
        const auto count = bjit::guest::Load<std::uint32_t>(ReferenceCountOf(header));
        if (count == 0)
        {
            if (!machine.LoadSection(*index))
            {
                log.Print(LogCategory::Sections, "load failed: {}", machine.GetExecutable()->GetSections()[*index].Name);
                return status::NoMemory;
            }
            log.Print(LogCategory::Sections, "loaded {}", machine.GetExecutable()->GetSections()[*index].Name);
            const auto fields = bjit::guest::Load<SectionHeader>(header);
            AdjustPageCount(fields.HeadReferenceCount, 1);
            AdjustPageCount(fields.TailReferenceCount, 1);
        }
        bjit::guest::Store(ReferenceCountOf(header), count + 1);
        return status::Success;
    }

    std::uint32_t SectionExports::Unload(bjit::guest::Address header)
    {
        const auto index = IndexOf(header);
        if (!index)
        {
            return status::InvalidParameter;
        }
        std::scoped_lock lock(mutex);
        const auto count = bjit::guest::Load<std::uint32_t>(ReferenceCountOf(header));
        if (count == 0)
        {
            return status::InvalidParameter;
        }
        bjit::guest::Store(ReferenceCountOf(header), count - 1);
        if (count == 1)
        {
            const auto fields = bjit::guest::Load<SectionHeader>(header);
            AdjustPageCount(fields.HeadReferenceCount, -1);
            AdjustPageCount(fields.TailReferenceCount, -1);
            static_cast<void>(machine.UnloadSection(*index));
            log.Print(LogCategory::Sections, "unloaded {}", machine.GetExecutable()->GetSections()[*index].Name);
        }
        return status::Success;
    }

    void SectionExports::Bind(ExportTable& exports)
    {
        // NTSTATUS XeLoadSection(PXBEIMAGE_SECTION Section)
        exports.Bind(ordinal::XeLoadSection, bjit::guest::CallingConvention::Stdcall, 1, [this](bjit::guest::CallFrame& frame)
        {
            frame.SetResult(Load(frame.GetArgument(0)));
        });
        // NTSTATUS XeUnloadSection(PXBEIMAGE_SECTION Section)
        exports.Bind(ordinal::XeUnloadSection, bjit::guest::CallingConvention::Stdcall, 1, [this](bjit::guest::CallFrame& frame)
        {
            frame.SetResult(Unload(frame.GetArgument(0)));
        });
    }
}
