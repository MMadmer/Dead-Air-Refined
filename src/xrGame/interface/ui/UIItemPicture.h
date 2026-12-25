// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The picture of an item made from its model, in place of its icon of the atlas (docs/dead-air/MODDING.md, "3D item
// icons").
#pragma once

#include "Include/xrRender/UIModelPicture.h"
#include "xrUICore/Static/UIStatic.h"

class CInventoryItem;

// ui_icons_3d
extern int g_ui_icons_3d;

namespace ItemPicture
{
// What the picture of the item shows as the item is now: its model with the attachments it wears. None for an item
// whose icon of the atlas is its picture.
std::optional<UIModelPicture> Of(CInventoryItem& item);
// The same for an item that is not there.
std::optional<UIModelPicture> Of(const shared_str& section);
// Draws the picture over the static's rectangle in the static's colour. False while there is none: the static draws its
// texture then.
bool Draw(CUIStatic& window, const UIModelPicture& model);
// Reads what the item sections say of their models: as a game starts, not as its first window of items opens.
void ReadSections();
} // namespace ItemPicture

// A static that shows an item.
class CUIItemIcon final : public CUIStatic
{
    using inherited = CUIStatic;

    std::optional<UIModelPicture> m_model;
    bool m_pictured{};

public:
    using inherited::inherited;

    void SetItem(CInventoryItem& item) { m_model = ItemPicture::Of(item); }
    void SetItem(const shared_str& section) { m_model = ItemPicture::Of(section); }
    // The picture stands in place of the texture, the attachments drawn over it included (CUIItemIconPart).
    const bool& Pictured() const { return m_pictured; }

    void DrawTexture() override;

    pcstr GetDebugType() override { return "CUIItemIcon"; }
};

// An attachment or a layer over an item's icon: the picture of the model shows it by itself.
class CUIItemIconPart final : public CUIStatic
{
    using inherited = CUIStatic;

    const bool& m_pictured;

public:
    CUIItemIconPart(pcstr name, const bool& pictured) : inherited(name), m_pictured(pictured) {}

    void Draw() override
    {
        if (!m_pictured)
            inherited::Draw();
    }

    pcstr GetDebugType() override { return "CUIItemIconPart"; }
};
