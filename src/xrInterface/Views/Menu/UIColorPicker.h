// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/UIMessages.h"

class CUIXml;
class CUIEditBox;
class CUIShape;

// A scale of ticks, each of the colour the value there gives. The mouse drags the runner, the gamepad and the arrows step.
class CUIColorScale final : public CUIWindow
{
public:
    CUIColorScale();
    ~CUIColorScale() override;

    std::function<u32(float)> colour;
    std::function<void(float)> moved;
    float step{ 0.01f };

    void Put(float at) { m_at = at; }
    // The mouse is let go of.
    void Release();

    void Draw() override;
    void Update() override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    pcstr GetDebugType() override { return "CUIColorScale"; }

private:
    void Move(float at);

    UIShown<float> m_at{ this };
    bool m_held{};
};

// The hues round a disc, the saturation out from its middle, bright for a dark colour too. The mouse drags the mark. A press
// of the gamepad takes it: the left stick and the directional pad lead the mark until the next press.
class CUIColorWheel final : public CUIWindow
{
public:
    CUIColorWheel();
    ~CUIColorWheel() override;

    std::function<void(float hue, float saturation)> moved;

    void Put(float hue, float saturation);
    // The mouse or the gamepad lets go of the mark.
    void Release();

    void Draw() override;
    void Update() override;
    bool OnMouseAction(float x, float y, EUIMessages mouse_action) override;
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    pcstr GetDebugType() override { return "CUIColorWheel"; }

private:
    void Point(Fvector2 at);
    void Take(bool taken);

    Fvector2 m_mark{}; // from the middle, in radii
    bool m_held{};
    bool m_taken{};
};

// A colour set on the wheel, by its hue, saturation and value, by its red, green and blue, or by the words of a designer: the
// hex of sRGB and of the linear colour. Beside them the colour it was and the one it is. The colour is opaque. The places come
// from the layout: <wheel>, <old>, <new>, <row_h> .. <row_b> with <caption>, <track> and <field>, <hex_srgb> and <hex_linear> with <caption>
// and <field>.
class CUIColorPicker final : public CUIWindow
{
public:
    CUIColorPicker();

    void InitPicker(CUIXml& xml, pcstr path);

    // sRGB colours: the one being set and the one it is set from
    void SetColor(u32 color);
    void SetOldColor(u32 color);
    [[nodiscard]] u32 Color() const;
    // Ends what the player is doing here: a drag, a field being typed into (its value taken when kept).
    void FinishInput(bool keep);

    // the player changed the colour
    std::function<void(u32)> onChange;

    void Draw() override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;
    pcstr GetDebugType() override { return "CUIColorPicker"; }

private:
    enum Row : u8
    {
        RowH,
        RowS,
        RowV,
        RowR,
        RowG,
        RowB,
        RowCount
    };

    // The colour with the value of a row at `at` of its scale.
    [[nodiscard]] u32 With(u8 row, float at) const;
    [[nodiscard]] float At(u8 row) const;
    void Set(u8 row, float at);
    void SetRgb(u32 color);
    void Changed();
    void Refresh();
    // False: the text does not read as a value.
    bool Commit(const CUIEditBox* field);

    float m_h{}, m_s{}, m_v{};
    u32 m_old_color{ 0xFF000000 };

    CUIShape* m_old{};
    CUIShape* m_new{};
    CUIColorWheel* m_wheel{};
    CUIColorScale* m_scales[RowCount]{};
    CUIEditBox* m_fields[RowCount]{};
    CUIEditBox* m_hexLinear{};
    CUIEditBox* m_hexSrgb{};
    const CUIEditBox* m_wrong{}; // what was typed there is no value
};
