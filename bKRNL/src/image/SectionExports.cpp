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
            bjit::Address VirtualAddress;
            std::uint32_t VirtualSize;
            std::uint32_t FileAddress;
            std::uint32_t FileSize;
            bjit::Address SectionName;
            std::uint32_t SectionReferenceCount;
            bjit::Address HeadReferenceCount;
            bjit::Address TailReferenceCount;
            std::uint8_t ShaHash[20];
        };

        static_assert(sizeof(SectionHeader) == 0x38);

        // The image header field that points at the section headers.
        constexpr bjit::Address s_SectionHeadersField = 0x120;

        bjit::Address referenceCountOf(bjit::Address header)
        {
            return header + static_cast<bjit::Address>(offsetof(SectionHeader, SectionReferenceCount));
        }

        // Pages shared with a neighbouring section count their users separately.
        void adjustPageCount(bjit::Address counter, std::int16_t change)
        {
            if (counter != 0)
            {
                bjit::store(counter, static_cast<std::uint16_t>(bjit::load<std::uint16_t>(counter) + change));
            }
        }
    }

    std::optional<std::size_t> SectionExports::indexOf(bjit::Address header) const
    {
        const bjit::XBEImage& image = *m_Recompiler.image();
        const auto first = bjit::load<bjit::Address>(image.baseAddress() + s_SectionHeadersField);
        if (header < first || (header - first) % sizeof(SectionHeader) != 0)
        {
            return std::nullopt;
        }
        const std::size_t index = (header - first) / sizeof(SectionHeader);
        return index < image.sections().size() ? std::optional(index) : std::nullopt;
    }

    void SectionExports::initialize()
    {
        const bjit::XBEImage& image = *m_Recompiler.image();
        const auto first = bjit::load<bjit::Address>(image.baseAddress() + s_SectionHeadersField);
        for (std::size_t index = 0; index < image.sections().size(); index++)
        {
            const bjit::Address header = first + static_cast<bjit::Address>(index * sizeof(SectionHeader));
            if (m_Recompiler.isSectionLoaded(index) && bjit::load<std::uint32_t>(referenceCountOf(header)) == 0)
            {
                const auto fields = bjit::load<SectionHeader>(header);
                adjustPageCount(fields.HeadReferenceCount, 1);
                adjustPageCount(fields.TailReferenceCount, 1);
                bjit::store<std::uint32_t>(referenceCountOf(header), 1);
            }
        }
    }

    std::uint32_t SectionExports::load(bjit::Address header)
    {
        const auto index = indexOf(header);
        if (!index)
        {
            return status::InvalidParameter;
        }
        std::scoped_lock lock(m_Mutex);
        const auto count = bjit::load<std::uint32_t>(referenceCountOf(header));
        if (count == 0)
        {
            if (!m_Recompiler.loadSection(*index))
            {
                m_Log.print(LogCategory::Sections, "could not load section {}", m_Recompiler.image()->sections()[*index].Name);
                return status::NoMemory;
            }
            m_Log.print(LogCategory::Sections, "loaded section {}", m_Recompiler.image()->sections()[*index].Name);
            const auto fields = bjit::load<SectionHeader>(header);
            adjustPageCount(fields.HeadReferenceCount, 1);
            adjustPageCount(fields.TailReferenceCount, 1);
        }
        bjit::store(referenceCountOf(header), count + 1);
        return status::Success;
    }

    std::uint32_t SectionExports::unload(bjit::Address header)
    {
        const auto index = indexOf(header);
        if (!index)
        {
            return status::InvalidParameter;
        }
        std::scoped_lock lock(m_Mutex);
        const auto count = bjit::load<std::uint32_t>(referenceCountOf(header));
        if (count == 0)
        {
            return status::InvalidParameter;
        }
        bjit::store(referenceCountOf(header), count - 1);
        if (count == 1)
        {
            const auto fields = bjit::load<SectionHeader>(header);
            adjustPageCount(fields.HeadReferenceCount, -1);
            adjustPageCount(fields.TailReferenceCount, -1);
            static_cast<void>(m_Recompiler.unloadSection(*index));
            m_Log.print(LogCategory::Sections, "unloaded section {}", m_Recompiler.image()->sections()[*index].Name);
        }
        return status::Success;
    }

    void SectionExports::bind(ExportTable& exports)
    {
        // NTSTATUS XeLoadSection(PXBEIMAGE_SECTION Section)
        exports.bind(ordinal::XeLoadSection, bjit::CallingConvention::Stdcall, 1, [this](bjit::CallFrame& frame)
        {
            frame.returns(load(frame.argument(0)));
        });
        // NTSTATUS XeUnloadSection(PXBEIMAGE_SECTION Section)
        exports.bind(ordinal::XeUnloadSection, bjit::CallingConvention::Stdcall, 1, [this](bjit::CallFrame& frame)
        {
            frame.returns(unload(frame.argument(0)));
        });
    }
}
