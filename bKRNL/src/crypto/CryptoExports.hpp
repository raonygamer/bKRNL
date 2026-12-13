#pragma once

#include "exports/ExportTable.hpp"

namespace bkrnl
{
    /// Binds the kernel's crypto exports the XDK uses for save signatures: XcSHAInit,
    /// XcSHAUpdate, XcSHAFinal and XcHMAC.
    ///
    /// @param exports The table to bind them in.
    void BindCryptoExports(ExportTable& exports);
}
