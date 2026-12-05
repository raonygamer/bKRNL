#pragma once

#include <string_view>

namespace bkrnl::host
{
    // Names the calling thread for debuggers and profilers. Some systems keep only the
    // first 15 characters.
    void nameThisThread(std::string_view name) noexcept;
}
