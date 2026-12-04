#include "objects/ObjectExports.hpp"

#include "Status.hpp"

namespace bkrnl
{
    namespace
    {
        namespace ordinal
        {
            constexpr std::uint32_t NtClose = 187;
        }
    }

    void bindObjectExports(ExportTable& exports, HandleTable& handles)
    {
        // NTSTATUS NtClose(HANDLE Handle)
        exports.bind(ordinal::NtClose, bjit::CallingConvention::Stdcall, 1, [&handles](bjit::CallFrame& frame)
        {
            frame.returns(handles.close(frame.argument(0)) ? status::Success : status::InvalidHandle);
        });
    }
}
