#include "host/ThreadName.hpp"

#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace bkrnl::host
{
    void nameThisThread(std::string_view name) noexcept
    {
        const std::wstring text(name.begin(), name.end());
        SetThreadDescription(GetCurrentThread(), text.c_str());
    }
}
