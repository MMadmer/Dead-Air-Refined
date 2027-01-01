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
    // The left button, the right one, or the wheel between them.
    void Mouse(int button) const
    {
        Part(-0.62f, -0.96f, 0.62f, 0.96f, 0.6f, fill, line);
        Part(-0.52f, 0.f, 0.52f, 0.06f, 0.f, line);
        if (button == MOUSE_1)
            Part(-0.5f, -0.84f, -0.08f, -0.08f, 0.36f, sign);
        else if (button == MOUSE_2)
            Part(0.08f, -0.84f, 0.5f, -0.08f, 0.36f, sign);
        else
            Part(-0.16f, -0.8f, 0.16f, -0.1f, 0.16f, sign);
    }

private:
    // A box of a part of the square, in halves of it.
    void Part(float left, float top, float right, float bottom, float radius, u32 c, u32 rim = 0) const
    {
        SUIShapeStyle style;
        style.fill = faded(c);
        style.line = faded(rim);
        style.border = rim ? m_half * 0.12f : 0.f;
        style.radius = m_half * radius;
        UIShape::Draw(Frect().set(m_centre.x + left * m_half * m_kx, m_centre.y + top * m_half,
            m_centre.x + right * m_half * m_kx, m_centre.y + bottom * m_half), style);
    }
};
} // namespace

namespace UIPadGlyph
{
bool InUse() { return pInput && pInput->IsCurrentInputTypeController(); }

bool Draw(int key, const Fvector2& centre, float size, float alpha)
{
    if (key <= MOUSE_INVALID || key >= XR_CONTROLLER_AXIS_MAX || key == XR_CONTROLLER_BUTTON_INVALID || key == XR_CONTROLLER_BUTTON_MAX)
        return false;

    const Painter p(centre, size, alpha);
    if (key < MOUSE_MAX)
    {
        p.Mouse(key);
        return true;
    }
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

namespace
{
bool is_sign(int key) { return key > MOUSE_INVALID && key < XR_CONTROLLER_AXIS_MAX; }

shared_str name_of(int key)
{
    string64 name{};
    pInput->GetKeyName(key, name, sizeof(name));
    return name;
}

CGameFont* words_font() { return UI().Font().Find("letterica18", 14.22f); }

float words_width(pcstr text)
{
    float words = words_font()->SizeOf_(text);
    UI().ClientToScreenScaledWidth(words); // from pixels to layout units, whatever it is called
    return words;
}

void write(pcstr text, const Fvector2& left, u32 c, float alpha)
{
    CGameFont* font = words_font();
    font->SetColor(subst_alpha(c, iFloor(color_get_A(c) * alpha + 0.5f)));
    font->SetAligment(CGameFont::alLeft);
    font->Out(UI().ClientToScreenScaledX(left.x), UI().ClientToScreenScaledY(left.y) - font->CurrentHeight_() * 0.5f, "%s", text);
}

void chip(int key, const Fvector2& left, float size, float alpha)
{
    const float kx = UI().get_current_kx();
    if (const SUIShapeSkin* skin = UITheme::Skin("key_chip"))
    {
        SUIShapeStyle plate = skin->looks[0];
        plate.fill = subst_alpha(plate.fill, iFloor(color_get_A(plate.fill) * alpha));
        plate.line = subst_alpha(plate.line, iFloor(color_get_A(plate.line) * alpha));
        UIShape::Draw(Frect().set(left.x, left.y - size * 0.5f, left.x + Width(key, size), left.y + size * 0.5f), plate);
    }
    write(name_of(key).c_str(), {left.x + size * 0.3f * kx, left.y}, color("pad_sign", 0xFFE2E0DA), alpha);
}
} // namespace

float Width(int key, float size)
{
    const float kx = UI().get_current_kx();
    return is_sign(key) ? size * kx : _max(words_width(name_of(key).c_str()) + size * 0.6f * kx, size * kx);
}

float HintWidth(int key, pcstr text, float size)
{
    return Width(key, size) + size * 0.3f * UI().get_current_kx() + words_width(text);
}

float DrawHint(int key, pcstr text, const Fvector2& left, float size, float alpha)
{
    const float width = Width(key, size);
    if (is_sign(key))
        Draw(key, {left.x + width * 0.5f, left.y}, size, alpha);
    else
        chip(key, left, size, alpha);
    write(text, {left.x + width + size * 0.3f * UI().get_current_kx(), left.y}, color("pad_words", color("pad_sign", 0xFFE2E0DA)), alpha);
    return HintWidth(key, text, size);
}

bool DrawInPlaceOf(CUIWindow& label, int key)
{
    constexpr float size = 19.f;
    Frect rect;
    label.GetAbsoluteRect(rect);
    return Draw(key, { rect.lt.x + size * 0.5f * UI().get_current_kx(), (rect.lt.y + rect.rb.y) * 0.5f }, size);
}
} // namespace UIPadGlyph
