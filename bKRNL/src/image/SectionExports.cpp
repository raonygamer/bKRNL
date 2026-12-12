#include "image/SectionExports.hpp"

#include "Status.hpp"

#include <cstddef>

namespace bkrnl
{
    namespace
    {
        namespace ordinal
        {
            constexpr std::uint32_t XeLoadSection = 327;
            constexpr std::uint32_t XeUnloadSection = 328;
        }

        // XBE_SECTION_HEADER, as the title sees it in its mapped headers.
        struct SectionHeader
        {
            std::uint32_t Flags;
            bjit::guest::Address VirtualAddress;
            std::uint32_t VirtualSize;
            std::uint32_t FileAddress;
            std::uint32_t FileSize;
            bjit::guest::Address SectionName;
            std::uint32_t SectionReferenceCount;
            bjit::guest::Address HeadReferenceCount;
            bjit::guest::Address TailReferenceCount;
            std::uint8_t ShaHash[20];
        };

        static_assert(sizeof(SectionHeader) == 0x38);

        // The image header field that points at the section headers.
        constexpr bjit::guest::Address s_SectionHeadersField = 0x120;

        bjit::guest::Address referenceCountOf(bjit::guest::Address header)
        {
            return header + static_cast<bjit::guest::Address>(offsetof(SectionHeader, SectionReferenceCount));
        }

        // Pages shared with a neighbouring section count their users separately.
        void adjustPageCount(bjit::guest::Address counter, std::int16_t change)
        {
            if (counter != 0)
            {
                bjit::guest::Store(counter, static_cast<std::uint16_t>(bjit::guest::Load<std::uint16_t>(counter) + change));
            }
        }
    }

    std::optional<std::size_t> SectionExports::indexOf(bjit::guest::Address header) const
    {
        const bjit::xbe::File& image = *m_Recompiler.GetExecutable();
        const auto first = bjit::guest::Load<bjit::guest::Address>(image.GetBaseAddress() + s_SectionHeadersField);
        if (header < first || (header - first) % sizeof(SectionHeader) != 0)
        {
            return std::nullopt;
        }
        const std::size_t index = (header - first) / sizeof(SectionHeader);
        return index < image.GetSections().size() ? std::optional(index) : std::nullopt;
    }

    void SectionExports::initialize()
    {
        const bjit::xbe::File& image = *m_Recompiler.GetExecutable();
        const auto first = bjit::guest::Load<bjit::guest::Address>(image.GetBaseAddress() + s_SectionHeadersField);
        for (std::size_t index = 0; index < image.GetSections().size(); index++)
        {
            const bjit::guest::Address header = first + static_cast<bjit::guest::Address>(index * sizeof(SectionHeader));
            if (m_Recompiler.IsSectionLoaded(index) && bjit::guest::Load<std::uint32_t>(referenceCountOf(header)) == 0)
            {
                const auto fields = bjit::guest::Load<SectionHeader>(header);
                adjustPageCount(fields.HeadReferenceCount, 1);
                adjustPageCount(fields.TailReferenceCount, 1);
                bjit::guest::Store<std::uint32_t>(referenceCountOf(header), 1);
            }
        }
    }

    std::uint32_t SectionExports::load(bjit::guest::Address header)
    {
        const auto index = indexOf(header);
        if (!index)
        {
            return status::InvalidParameter;
        }
        std::scoped_lock lock(m_Mutex);
        const auto count = bjit::guest::Load<std::uint32_t>(referenceCountOf(header));
        if (count == 0)
        {
            if (!m_Recompiler.LoadSection(*index))
            {
                m_Log.print(LogCategory::Sections, "load failed: {}", m_Recompiler.GetExecutable()->GetSections()[*index].Name);
                return status::NoMemory;
            }
            m_Log.print(LogCategory::Sections, "loaded {}", m_Recompiler.GetExecutable()->GetSections()[*index].Name);
            const auto fields = bjit::guest::Load<SectionHeader>(header);
            adjustPageCount(fields.HeadReferenceCount, 1);
            adjustPageCount(fields.TailReferenceCount, 1);
        }
        bjit::guest::Store(referenceCountOf(header), count + 1);
        return status::Success;
    }

    std::uint32_t SectionExports::unload(bjit::guest::Address header)
    {
        const auto index = indexOf(header);
        if (!index)
        {
            return status::InvalidParameter;
        }
        std::scoped_lock lock(m_Mutex);
        const auto count = bjit::guest::Load<std::uint32_t>(referenceCountOf(header));
        if (count == 0)
        {
            return status::InvalidParameter;
        }
        bjit::guest::Store(referenceCountOf(header), count - 1);
        if (count == 1)
        {
            const auto fields = bjit::guest::Load<SectionHeader>(header);
            adjustPageCount(fields.HeadReferenceCount, -1);
            adjustPageCount(fields.TailReferenceCount, -1);
            static_cast<void>(m_Recompiler.UnloadSection(*index));
            m_Log.print(LogCategory::Sections, "unloaded {}", m_Recompiler.GetExecutable()->GetSections()[*index].Name);
        }
        return status::Success;
    }

    void SectionExports::bind(ExportTable& exports)
    {
        // NTSTATUS XeLoadSection(PXBEIMAGE_SECTION Section)
        exports.bind(ordinal::XeLoadSection, bjit::guest::CallingConvention::Stdcall, 1, [this](bjit::guest::CallFrame& frame)
        {
            frame.SetResult(load(frame.GetArgument(0)));
        });
        // NTSTATUS XeUnloadSection(PXBEIMAGE_SECTION Section)
        exports.bind(ordinal::XeUnloadSection, bjit::guest::CallingConvention::Stdcall, 1, [this](bjit::guest::CallFrame& frame)
        {
            frame.SetResult(unload(frame.GetArgument(0)));
        });
    }
}
