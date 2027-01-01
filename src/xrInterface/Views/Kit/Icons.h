// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrUICore/ui_defs.h"
#include "xrCore/Tuning.h"

// The shaders of the sheets pictures are cut from, one a sheet, made when it is first drawn.
namespace ui::icons
{
// configs\engine\icon_sheets.ltx
struct Sheets
{
    Fvector2 cell;
    shared_str things;

    void Read(const Tuning::Section& in)
    {
        in(cell, "cell");
        in(things, "things");
    }
};
inline const Tuning::Table<Sheets> g_sheets{"engine_icon_sheets"};

// No texture: the sheet of the items.
const ui_shader& Of(const shared_str& texture);
void Drop();
} // namespace ui::icons
