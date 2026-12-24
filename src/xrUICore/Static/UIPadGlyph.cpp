// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "UIPadGlyph.h"
#include "UIShape.h"

#include "xrEngine/xr_gamepad.h"
#include "xrEngine/xr_input.h"

namespace
{
using Kind = SUIShapeStyle::Kind;

// What xms_ui_glyphs.h writes for a number of g_letter.
constexpr int letter(char c)
{
    constexpr std::string_view letters = "ABXYLRTZPS1234+-";
    return int(letters.find(c)) + 1;
}
constexpr float word(std::string_view text)
{
    return float(letter(text[0]) + (text.size() > 1 ? 32 * letter(text[1]) : 0));
}

u32 color(pcstr name, u32 fallback)
{
    UITheme::Color(name, fallback);
    return fallback;
}

class Painter
{
    Fvector2 m_centre;
    float m_half, m_kx, m_alpha;

    u32 faded(u32 c) const { return subst_alpha(c, iFloor(color_get_A(c) * m_alpha + 0.5f)); }
    Frect box(float scale) const
    {
        const float h = m_half * scale;
        return Frect().set(m_centre.x - h * m_kx, m_centre.y - h, m_centre.x + h * m_kx, m_centre.y + h);
    }

public:
    const u32 fill = color("pad_fill", 0xE81A1918), line = color("pad_line", 0x90E2E0DA), sign = color("pad_sign", 0xFFE2E0DA);

    Painter(const Fvector2& centre, float size, float alpha)
        : m_centre(centre), m_half(size * 0.5f), m_kx(UI().get_current_kx()), m_alpha(alpha) {}

    void Sign(Kind kind, float scale, u32 c, float fraction = 1.f) const
    {
        SUIShapeStyle style;
        style.kind = kind;
        style.fill = faded(c);
        style.fraction = fraction;
        UIShape::Draw(box(scale), style);
    }
    void Letters(std::string_view text, float scale, u32 c) const { Sign(Kind::PadLetters, scale, c, word(text)); }

    void Disc(u32 rim) const
    {
        SUIShapeStyle style;
        style.fill = faded(fill);
        style.line = faded(rim);
        style.border = m_half * 0.12f;
        style.radius = m_half;
        UIShape::Draw(box(1.f), style);
    }
    void Face(Kind kind, float scale, u32 c, float fraction = 1.f) const
    {
        Disc(subst_alpha(c, color_get_A(line)));
        Sign(kind, scale, c, fraction);
    }
    // part: 1 the left bumper, 2 the right one, 3 the left trigger, 4 the right one
    void Shoulder(int part, std::string_view text) const
    {
        Sign(Kind::PadShoulder, 1.08f, line, float(part));
        Sign(Kind::PadShoulder, 0.95f, fill | 0xFF000000, float(part));
        Letters(text, text.size() > 1 ? 0.68f : 0.52f, sign);
    }
    void Stick(std::string_view text) const
    {
        Disc(line);
        Sign(Kind::PadStick, 0.86f, sign);
        Letters(text, 0.34f, fill | 0xFF000000);
    }
    void Button(std::string_view text) const
    {
        Disc(line);
        Letters(text, text.size() > 1 ? 0.7f : 0.56f, sign);
    }
};
} // namespace

namespace UIPadGlyph
{
bool InUse() { return pInput && pInput->IsCurrentInputTypeController(); }

bool Draw(int key, const Fvector2& centre, float size, float alpha)
{
    if (key <= XR_CONTROLLER_BUTTON_INVALID || key >= XR_CONTROLLER_AXIS_MAX || key == XR_CONTROLLER_BUTTON_MAX)
        return false;

    const Painter p(centre, size, alpha);
    const GamepadFamily family = pInput->GetGamepadFamily();
    const bool ps = family == GamepadFamily::PlayStation, nx = family == GamepadFamily::Nintendo;
    const u32 green = color("pad_green", 0xFF86BF62), red = color("pad_red", 0xFFD9624F), blue = color("pad_blue", 0xFF6C9FDB),
              yellow = color("pad_yellow", 0xFFDDB64C), pink = color("pad_pink", 0xFFCB8DB8);

    // The places of the face buttons are the same on every gamepad, their signs are not.
    const auto face = [&](std::string_view xbox, u32 c, Kind shape, u32 shape_color, std::string_view nintendo)
    {
        if (ps)
            p.Face(shape, 0.52f, shape_color);
        else if (nx)
            p.Button(nintendo);
        else
            p.Face(Kind::PadLetters, 0.56f, c, word(xbox));
    };

    switch (key)
    {
    case XR_CONTROLLER_BUTTON_A: face("A", green, Kind::PadCross, blue, "B"); break;
    case XR_CONTROLLER_BUTTON_B: face("B", red, Kind::PadCircle, red, "A"); break;
    case XR_CONTROLLER_BUTTON_X: face("X", blue, Kind::PadSquare, pink, "Y"); break;
    case XR_CONTROLLER_BUTTON_Y: face("Y", yellow, Kind::PadTriangle, green, "X"); break;

    case XR_CONTROLLER_BUTTON_LEFTSHOULDER: p.Shoulder(1, ps ? "L1" : nx ? "L" : "LB"); break;
    case XR_CONTROLLER_BUTTON_RIGHTSHOULDER: p.Shoulder(2, ps ? "R1" : nx ? "R" : "RB"); break;
    case XR_CONTROLLER_AXIS_TRIGGER_LEFT: p.Shoulder(3, ps ? "L2" : nx ? "ZL" : "LT"); break;
    case XR_CONTROLLER_AXIS_TRIGGER_RIGHT: p.Shoulder(4, ps ? "R2" : nx ? "ZR" : "RT"); break;

    case XR_CONTROLLER_AXIS_LEFT: p.Stick("L"); break;
    case XR_CONTROLLER_AXIS_RIGHT: p.Stick("R"); break;
    case XR_CONTROLLER_BUTTON_LEFTSTICK: p.Button(ps ? "L3" : "LS"); break;
    case XR_CONTROLLER_BUTTON_RIGHTSTICK: p.Button(ps ? "R3" : "RS"); break;

    case XR_CONTROLLER_BUTTON_START:
        nx ? p.Button("+") : p.Face(Kind::PadMenu, 0.6f, p.sign);
        break;
    case XR_CONTROLLER_BUTTON_BACK:
        nx ? p.Button("-") : p.Face(Kind::PadView, 0.66f, p.sign);
        break;
    case XR_CONTROLLER_BUTTON_TOUCHPAD: p.Sign(Kind::PadTouch, 1.f, p.sign); break;

    case XR_CONTROLLER_BUTTON_DPAD_UP:
    case XR_CONTROLLER_BUTTON_DPAD_DOWN:
    case XR_CONTROLLER_BUTTON_DPAD_LEFT:
    case XR_CONTROLLER_BUTTON_DPAD_RIGHT:
        p.Sign(Kind::DPad, 1.06f, p.line, 1.f);
        p.Sign(Kind::DPad, 0.94f, p.fill | 0xFF000000, 1.f);
        p.Sign(Kind::DPad, 0.94f, p.sign, key == XR_CONTROLLER_BUTTON_DPAD_UP ? 2.f : key == XR_CONTROLLER_BUTTON_DPAD_RIGHT ? 3.f :
                key == XR_CONTROLLER_BUTTON_DPAD_DOWN ? 4.f : 5.f);
        break;

    case XR_CONTROLLER_BUTTON_PADDLE1: p.Button("P1"); break;
    case XR_CONTROLLER_BUTTON_PADDLE2: p.Button("P2"); break;
    case XR_CONTROLLER_BUTTON_PADDLE3: p.Button("P3"); break;
    case XR_CONTROLLER_BUTTON_PADDLE4: p.Button("P4"); break;
    default: return false;
    }
    return true;
}

float HintWidth(pcstr text, float size)
{
    float words = UI().Font().pFontLetterica18Russian->SizeOf_(text);
    UI().ClientToScreenScaledWidth(words); // from pixels to layout units, whatever it is called
    return size * 1.3f * UI().get_current_kx() + words;
}

float DrawHint(int key, pcstr text, const Fvector2& left, float size, float alpha)
{
    const float kx = UI().get_current_kx();
    Draw(key, { left.x + size * 0.5f * kx, left.y }, size, alpha);

    CGameFont* font = UI().Font().pFontLetterica18Russian;
    const u32 text_color = color("pad_sign", 0xFFE2E0DA);
    font->SetColor(subst_alpha(text_color, iFloor(color_get_A(text_color) * alpha + 0.5f)));
    font->SetAligment(CGameFont::alLeft);
    font->Out(UI().ClientToScreenScaledX(left.x + size * 1.3f * kx),
        UI().ClientToScreenScaledY(left.y) - font->CurrentHeight_() * 0.5f, "%s", text);
    return HintWidth(text, size);
}

bool DrawInPlaceOf(CUIWindow& label, int key)
{
    constexpr float size = 19.f;
    Frect rect;
    label.GetAbsoluteRect(rect);
    return Draw(key, { rect.lt.x + size * 0.5f * UI().get_current_kx(), (rect.lt.y + rect.rb.y) * 0.5f }, size);
}
} // namespace UIPadGlyph
