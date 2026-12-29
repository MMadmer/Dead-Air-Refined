// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrInterface/Views/Items/UIItemScales.h"
#include "xrUICore/Static/UIShapeStyle.h"

class CUIShape;

// What a thing does, told in numbers: a sign and a number each. The rows of a medicine, a meal or an artefact are nodes of
// the layout, those of upgrades are the properties the thing has, each of one look. With flow="1" they stand side by side and
// go on in the next line, without it one under another.
class CUIItemFacts final : public CUIWindow
{
    using inherited = CUIWindow;

public:
    using inherited::inherited;

    // Of booster_params or af_params: a child of the node for each row.
    bool InitFacts(CUIXml& xml, pcstr node);
    // Of <node>: upgr_line, icon, text; signs, with a shape named after each property that is drawn by one.
    bool InitEffects(CUIXml& xml, pcstr node);

    // False: there is nothing to tell.
    bool ShowFacts(std::span<const ui::ItemFact> facts);
    bool ShowEffects(std::span<const ui::EffectView> effects);
    // As wide as the longest of the rows that stand one under another is with its words. Returns the width.
    float FitWidth();

    pcstr GetDebugType() override { return "CUIItemFacts"; }

private:
    struct SRow
    {
        shared_str name;
        CUIWindow* cell{};
        CUIStatic* sign{};
        CUIShape* drawn{}; // the sign of a property without a texture
        CUIStatic* value{};
        CUIStatic* words{}; // the name where it has a place of its own
        CUIStatic* time{}; // how long it works yet
        float magnitude{1.f};
        int decimals{};
        bool with_sign{}; // a plus before what is more than nothing
        bool worded{}; // the name stands beside the sign
        shared_str unit;
        shared_str picture, picture_bad; // of a sign that is a texture
        std::optional<u32> good, bad; // the layout's own colours of the number
    };

    void ReadBlock(CUIXml& xml, pcstr node, pcstr line, float bottom);
    void Begin();
    void Place(const SRow& row, bool number);
    bool End();
    SRow& EffectAt(size_t index);

    CUIItemRule m_rule;
    xr_vector<SRow> m_rows;

    // Those that are shown, with the length each takes in a line.
    struct SShown
    {
        CUIWindow* cell;
        float length;
    };
    xr_vector<SShown> m_shown;

    // the look of a property
    CUIStatic* m_effect_sign{};
    CUIStatic* m_effect_words{};
    xr_vector<std::pair<shared_str, SUIShapeStyle>> m_signs;
    float m_effect_height{};

    bool m_flow{};
    float m_step{}, m_gap{}, m_bottom{};
};
