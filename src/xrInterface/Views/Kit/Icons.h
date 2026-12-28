// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "Include/xrRender/UIShader.h"

// A cell of the sheets of items and of people, in pixels.
#define INV_GRID_WIDTH 50.0f
#define INV_GRID_HEIGHT 50.0f
#define ICON_GRID_WIDTH 64.0f
#define ICON_GRID_HEIGHT 64.0f
// A face in the inventory and in the trade, and a man at full height, in cells.
#define CHAR_ICON_WIDTH 2
#define CHAR_ICON_HEIGHT 2
#define CHAR_ICON_FULL_WIDTH 2
#define CHAR_ICON_FULL_HEIGHT 5

#define TRADE_ICONS_SCALE (4.f / 5.f)

// The shaders of the sheets pictures are cut from, one a sheet, made when it is first drawn.
namespace ui::icons
{
inline constexpr pcstr Equipment = "ui" DELIMITER "ui_icon_equipment";

// No texture: the sheet of the items.
const ui_shader& Of(const shared_str& texture);
void Drop();
} // namespace ui::icons
