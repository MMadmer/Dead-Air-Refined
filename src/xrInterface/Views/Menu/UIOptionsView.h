// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrUICore/Windows/UIWindow.h"

class CUIShape;

// The pane beside the rows of the options: a thing drawn with the values the rows show now, for the row under the cursor.
// Which one a row has is said by the data of the pages (dead_air_x64_option_pages.ltx); most have none.
class CUIOptionsView final : public CUIWindow
{
public:
    CUIOptionsView();

    // crosshair, stick, pad, scale, safe, subtitle; any other is none.
    void Look(pcstr kind);
    // A value of the row, by the name the kind knows it by.
    void Set(pcstr name, float value);

    void Draw() override;
    void Update() override;
    pcstr GetDebugType() override { return "CUIOptionsView"; }

private:
    enum class Kind : u8
    {
        None,
        Crosshair,
        Stick,
        Pad,
        Scale,
        Safe,
        Subtitle,
    };
    static constexpr pcstr Names[] = { "none", "crosshair", "stick", "pad", "scale", "safe", "subtitle" };

    [[nodiscard]] float Value(pcstr name, float otherwise) const;
    // A box of `size` points of the interface's height round the middle of the pane, moved by `off`.
    [[nodiscard]] Frect Round(const Fvector2& off, const Fvector2& size) const;

    void DrawCrosshair() const;
    void DrawStick() const;
    void DrawPad() const;
    void DrawScale() const;
    void DrawSafe() const;
    void DrawSubtitle() const;

    UIShown<Kind> m_kind{ this };
    xr_vector<std::pair<shared_str, float>> m_values;
    CUIShape* m_stick; // where the stick is held now
    bool m_pad_there{};
};
