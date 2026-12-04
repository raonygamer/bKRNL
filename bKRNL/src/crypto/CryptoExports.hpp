#pragma once

#include "exports/ExportTable.hpp"

namespace bkrnl
{
    // The kernel's crypto exports the XDK uses for save signatures.
    void bindCryptoExports(ExportTable& exports);
}
