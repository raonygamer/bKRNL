#pragma once

#include "Log.hpp"
#include "exports/ExportTable.hpp"

#include <bjit/guest/Machine.hpp>

#include <mutex>

namespace bkrnl
{
    // XeLoadSection and XeUnloadSection: reference counted loading of the image's sections,
    // with the counts in the title's section headers, as XAPI reads them.
    class SectionExports
    {
    public:
        SectionExports(bjit::guest::Machine& recompiler, const Log& log) noexcept :
            m_Recompiler(recompiler),
            m_Log(log)
        {
        }

        // Counts one reference for each section the image loaded at start, as the Xbox's
        // loader does, so that the title can unload it.
        void initialize();
        void bind(ExportTable& exports);

    private:
        // The section's index, or nothing when header is not one of the image's headers.
        std::optional<std::size_t> indexOf(bjit::guest::Address header) const;
        std::uint32_t load(bjit::guest::Address header);
        std::uint32_t unload(bjit::guest::Address header);

        bjit::guest::Machine& m_Recompiler;
        const Log& m_Log;
        std::mutex m_Mutex;
    };
}
