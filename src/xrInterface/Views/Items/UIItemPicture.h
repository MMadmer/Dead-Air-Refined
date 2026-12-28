// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The picture of an item: made from its model (docs/dead-air/MODDING.md, "3D item icons"), or cut from the sheet of its
// icons with everything that lies over the icon.
#pragma once

#include "xrInterface/Model/Items.h"
#include "xrUICore/Static/UIStatic.h"

// ui_icons_3d
extern int g_ui_icons_3d;

namespace ItemPicture
{
// Draws the item over `rect`, absolute, in units of the interface. Upright: turned by a quarter, its right end at the
// top.
void Draw(const ui::ItemView& view, const Frect& rect, bool upright, u32 color);
// The place of the item inside of `room`: in the middle, of its own proportions, its cell no larger than `cell` units
// of height; 0: as large as the room lets it be.
Frect Fit(const ui::ItemView& view, const Frect& room, bool upright, float cell = 0.f);
} // namespace ItemPicture

// A static that shows an item, whole and undistorted, in the middle of itself.
class CUIItemIcon final : public CUIStatic
{
    using inherited = CUIStatic;

    UIShown<ui::ItemView> m_view{this};
    UIShown<bool> m_upright{this};
    UIShown<float> m_cell{this};

public:
    using inherited::inherited;
    using inherited::Show;

    // What stands on its end lies turned in a high window; `cell`: how high a cell of the item is at the most, 0: any.
    void Show(const ui::ItemView& view, bool upright = false, float cell = 0.f);
    [[nodiscard]] const ui::ItemView& view() const { return m_view; }

    void DrawTexture() override;

    pcstr GetDebugType() override { return "CUIItemIcon"; }
};
