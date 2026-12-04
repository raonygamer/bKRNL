#pragma once

#include "exports/ExportTable.hpp"
#include "objects/HandleTable.hpp"

namespace bkrnl
{
    // Binds the exports that manage handles and objects in general.
    void bindObjectExports(ExportTable& exports, HandleTable& handles);
}
