// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrInterface/Stage/InputRow.h"
#include "xrUICore/Windows/UIWindow.h"

// The strip along the lower edge of a window that says what the buttons do: the signs of the device the player holds, pages
// and filters at the left end, the rest at the right one, the way back last. It takes the rows of its window
// (SInputRow) and is drawn again only when they say something else. A click on a key's words is a press of the key.
class CUIHintStrip final : public CUIWindow
{
public:
    CUIHintStrip() : CUIWindow("hint_strip") {}

    using CUIWindow::Show;
    void Show(xr_vector<SHint>&& hints);
    // Of all that is written, with the gaps.
    [[nodiscard]] float Length() const;
    [[nodiscard]] bool Empty() const { return m_hints.empty(); }

    void Draw() override;
    bool OnMouseDown(int mouse_btn) override;
    bool OnDbClick() override { return OnMouseDown(MOUSE_1); }
    pcstr GetDebugType() override { return "CUIHintStrip"; }

private:
    // Every hint with the left end of its words, from the left edge of the strip.
    template <class Visit>
    void Each(Visit&& visit) const;

    xr_vector<SHint> m_hints;
};
