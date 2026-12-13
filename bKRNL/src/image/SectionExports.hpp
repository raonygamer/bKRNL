#pragma once

#include "Log.hpp"
#include "exports/ExportTable.hpp"

#include <bjit/guest/Machine.hpp>

#include <mutex>

namespace bkrnl
{
    /// XeLoadSection and XeUnloadSection: reference counted loading of the image's sections,
    /// with the counts in the title's section headers, as XAPI reads them.
    class SectionExports
    {
    public:
        /// Makes the exports for the machine's image.
        ///
        /// @param guestMachine The machine, which loads and unloads the sections and must
        ///        outlive the exports.
        /// @param logSink Receives the sections loaded and unloaded, as
        ///        LogCategory::Sections.
        SectionExports(bjit::guest::Machine& guestMachine, const Log& logSink) noexcept :
            machine(guestMachine),
            log(logSink)
        {
        }

        /// Counts one reference for each section the image loaded at start that has none, as
        /// the Xbox's loader does, so that the title can unload it.
        void Initialize();
        /// Binds XeLoadSection and XeUnloadSection.
        ///
        /// @param exports The table to bind them in.
        void Bind(ExportTable& exports);

    private:
        /// Finds a section by its header.
        ///
        /// @param header A section header's guest address.
        /// @return The section's index, or nothing when @p header is not one of the image's
        ///         section headers.
        std::optional<std::size_t> IndexOf(bjit::guest::Address header) const;
        /// XeLoadSection: counts a reference to a section, loading it where it had none.
        ///
        /// NTSTATUS XeLoadSection(PXBEIMAGE_SECTION Section)
        ///
        /// @param header The section's header.
        /// @return Success; InvalidParameter where @p header is no section header, NoMemory
        ///         where the section cannot be loaded.
        std::uint32_t Load(bjit::guest::Address header);
        /// XeUnloadSection: takes a reference to a section away, unloading it with the last.
        ///
        /// NTSTATUS XeUnloadSection(PXBEIMAGE_SECTION Section)
        ///
        /// @param header The section's header.
        /// @return Success; InvalidParameter where @p header is no section header or the
        ///         section has no reference.
        std::uint32_t Unload(bjit::guest::Address header);

        bjit::guest::Machine& machine; ///< Loads and unloads the sections.
        const Log& log;                ///< Receives the sections loaded and unloaded.
        std::mutex mutex;              ///< Serializes the reference counts' updates.
    };
}
