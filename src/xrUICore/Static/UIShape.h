// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/ScrollView/UIScrollView.h"

class CUIXml;

#include "xrUICore/Static/UIShapeStyle.h"

namespace UIShape
{
// `rect` is absolute, in layout units. The shader is created on first use.
void Draw(ui_shader& shader, const Frect& rect, const SUIShapeStyle& style);
// The same with the shader every skinned window shares (UICore keeps it).
void Draw(const Frect& rect, const SUIShapeStyle& style);
// Many boxes of one size and one style in one draw: the cells of an item grid. `centres` are
// absolute, in layout units; `colors` (ARGB, one per centre) replace the style's fill when given.
void DrawBatch(const Fvector2& size, const xr_vector<Fvector2>& centres, const xr_vector<u32>* colors,
    const SUIShapeStyle& style);
// fill="#rrggbb[aa]|$name" line border radius soft fraction segment gap kind="box|star|...|trefoil|...|glass|..." grain
// depth soot ends from every sides="lrtb" mark="low|left|top" mark_color mark_size frame="#rrggbb[aa]|$name" frame_out of
// the node; what the node leaves out keeps its value.
void Read(const CUIXml& xml, pcstr path, size_t index, SUIShapeStyle& style);
// "#rrggbb", "#rrggbbaa" or "$name", a colour of the theme (ui_theme.xml), "$name#aa" with an alpha of its own. No text is
// `fallback`; so is any other text, and the log names it once.
u32 ParseColor(pcstr text, u32 fallback);
// The colour an attribute of the first `path` holds.
u32 ReadColor(const CUIXml& xml, pcstr path, pcstr attribute, u32 fallback);
SUIShapeStyle::Kind ParseKind(pcstr text, SUIShapeStyle::Kind fallback);
// the same without a word in the log: false when `text` names no shape
bool FindKind(pcstr text, SUIShapeStyle::Kind& kind);

// A window's skin from its layout node: shape="style" names a look of the theme; a <shape> child
// takes style="..." and its own attributes over it, and <highlight/> <pushed/> <checked/>
// <disabled/> children for the states. Null when the node asks for neither.
std::unique_ptr<SUIShapeSkin> ReadSkin(const CUIXml& xml, pcstr path, size_t index);
// The attributes of `path` over every look of `skin` that does not set them itself, and its state
// children over their looks: a state keeps what it sets, like a CSS rule over its parent's.
void ReadSkinNode(const CUIXml& xml, pcstr path, size_t index, SUIShapeSkin& skin);

// The looks of a button, in CUIShapeButton::Look order: <normal/> <highlight/> <pushed/>
// <checked/> <disabled/> under `path`, each a shape with text="#rrggbb[aa]" for the caption; a
// look the layout leaves out is the normal one.
inline constexpr size_t LookCount = SUIShapeSkin::Count;
void ReadLooks(
    const CUIXml& xml, pcstr path, size_t index, SUIShapeStyle (&looks)[LookCount], u32 (&text)[LookCount], u32 defaultText);
} // namespace UIShape

// The named looks and colours every layout may use: ui_theme.xml, then every ui_theme_*.xml in
// name order, a later definition of a name replacing the earlier one. A mod restyles the
// interface with one small file of its own.
namespace UITheme
{
const SUIShapeSkin* Skin(pcstr name);
// The look that stands for a picture of the game's own (ui_looks.xml), by the described texture a window draws of it: a
// static's own, a button's `_e`, a frame's `_back`. Null when the table does not name it, or when it is not the game's own
// any more: a mod draws it from another place or ships its own sheet, and what the mod drew is shown.
const SUIShapeSkin* Picture(pcstr piece);
bool Color(pcstr name, u32& color);
// read again on the next use: the UI is being rebuilt
void Reset();

// The palettes the player chooses from (ui_themes.xml): the seeds of each and, where they do not say enough, colours of its
// own. The first is in use until another is chosen.
struct SPalette
{
    shared_str name, title; // the title is the id of a string
    xr_map<shared_str, u32> seeds, colors;
};
const xr_vector<SPalette>& Palettes();
shared_str Palette();
// What the player chose, kept while the module that brings it is away; none: the one in use.
shared_str ChosenPalette();
void ChoosePalette(pcstr name);

// The seeds of the palette (<seed> of ui_theme.xml): the colours a <color follow="seed"> turns with. The
// player may choose others (Options -> Game -> Interface); a chosen seed holds until it is reset, and the
// theme is read again with it.
bool DefaultSeed(pcstr name, u32& color);
bool Seed(pcstr name, u32& color);
bool SeedChosen(pcstr name);
void SetSeed(pcstr name, u32 color);
void ResetSeed(pcstr name);
} // namespace UITheme

// A shape as a window: a panel, a separator, a shadow, a badge, an icon.
class CUIShape final : public CUIWindow
{
public:
    CUIShape() : CUIWindow("CUIShape") {}

    UIShown<SUIShapeStyle> style{this};

    void Draw() override;
    pcstr GetDebugType() override { return "CUIShape"; }

private:
    ui_shader m_shader;
};

// A scroll view whose scrollbar is a thin shape at its right edge instead of the textured stock
// one. The stock bar still keeps the range: the wheel and a drag of the content scroll it.
class CUIShapeScrollView final : public CUIScrollView
{
public:
    SUIShapeStyle track;
    SUIShapeStyle thumb;
    float barWidth; // in 768-line units

    CUIShapeScrollView();
    void Draw() override;
    // the scroll view's own attributes, then <track/> and <thumb/> and bar_width
    void InitLooks(const CUIXml& xml, pcstr path, size_t index);
    pcstr GetDebugType() override { return "CUIShapeScrollView"; }

private:
    ui_shader m_shader;
};

// A button drawn as a shape, with a look per state. Checked is a tab or a filter that is on.
class CUIShapeButton final : public CUIButton
{
public:
    enum Look : u8
    {
        lookNormal,
        lookHighlight, // under the cursor or the keyboard focus
        lookPushed,
        lookChecked,
        lookDisabled,
        lookCount,
    };
    static_assert(lookCount == UIShape::LookCount);

    CUIShapeButton();

    SUIShapeStyle looks[lookCount];
    u32 textColors[lookCount]{};
    // a glyph drawn at the left of the caption, in the caption's colour; Kind::Box is none
    UIShown<SUIShapeStyle::Kind> icon{this, SUIShapeStyle::Kind::Box};
    float iconSize{};
    UIShown<bool> checked{this};

    void Draw() override;
    // UIShape::ReadLooks, and icon="search" icon_size="12" on the button's own node
    void InitLooks(const CUIXml& xml, pcstr path, size_t index);
    Look CurrentLook() const;
    pcstr GetDebugType() override { return "CUIShapeButton"; }

private:
    ui_shader m_shader;
};

// A row of a list: `back`, a child of the row, takes the look of a button's state - checked while the row is selected,
// highlighted under the cursor.
class CUIShapeRow : public CUIWindow
{
public:
    explicit CUIShapeRow(pcstr name) : CUIWindow(name) {}

    SUIShapeStyle looks[UIShape::LookCount];
    CUIShape* back{};
    UIShown<bool> selected{this};

    void Draw() override;
    void InitLooks(const CUIXml& xml, pcstr path, size_t index);
    pcstr GetDebugType() override { return "CUIShapeRow"; }
};
