#pragma once

#include <string_view>

namespace bkrnl::host
{
    /// Names the calling thread for debuggers and profilers.
    ///
    /// @param name The name; Linux keeps only its first 15 characters.
    void NameThisThread(std::string_view name) noexcept;
}
