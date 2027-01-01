// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "UIPadGlyph.h"
#include "UIShape.h"
#include "TunedColor.h"

#include "xrEngine/xr_gamepad.h"
#include "xrEngine/xr_input.h"

namespace
{
using Kind = SUIShapeStyle::Kind;

struct SignSizes
{
    float rim, letter, two_letters, shape, menu, view, stick, stick_letter, shoulder, shoulder_rim, shoulder_letter,
        shoulder_two_letters, cross, cross_rim;

    void Read(const Tuning::Section& in)
    {
        in(rim, "rim");
        in(letter, "letter");
        in(two_letters, "two_letters");
        in(shape, "shape");
        in(menu, "menu");
        in(view, "view");
        in(stick, "stick");
        in(stick_letter, "stick_letter");
        in(shoulder, "shoulder");
        in(shoulder_rim, "shoulder_rim");
        in(shoulder_letter, "shoulder_letter");
        in(shoulder_two_letters, "shoulder_two_letters");
        in(cross, "cross");
        in(cross_rim, "cross_rim");
    }
};
const Tuning::Table<SignSizes> g_sizes{"engine_button_signs"};

struct MouseSign
{
    Fvector4 body, middle, left, right, wheel;
    float body_corner, button_corner, wheel_corner;

    void Read(const Tuning::Section& in)
    {
        in(body, "body");
        in(body_corner, "body_corner");
        in(middle, "middle");
        in(left, "left");
        in(right, "right");
        in(button_corner, "button_corner");
        in(wheel, "wheel");
        in(wheel_corner, "wheel_corner");
    }
};
const Tuning::Table<MouseSign> g_mouse{"engine_button_sign_mouse"};

struct SignColours
{
    u32 fill, line, sign, green, red, blue, yellow, pink;

    void Read(const Tuning::Section& in)
    {
        ui::tuned::Color(in, fill, "fill");
        ui::tuned::Color(in, line, "line");
        ui::tuned::Color(in, sign, "sign");
        ui::tuned::Color(in, green, "green");
        ui::tuned::Color(in, red, "red");
        ui::tuned::Color(in, blue, "blue");
        ui::tuned::Color(in, yellow, "yellow");
        ui::tuned::Color(in, pink, "pink");
    }
};
const Tuning::Table<SignColours> g_colours{"engine_button_sign_colours"};

struct SignWords
{
    shared_str font;
    float font_height, gap, key_edge, in_place;

    void Read(const Tuning::Section& in)
    {
        in(font, "font");
        in(font_height, "font_height");
        in(gap, "gap");
        in(key_edge, "key_edge");
        in(in_place, "in_place");
    }
};
const Tuning::Table<SignWords> g_words{"engine_button_sign_words"};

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
    const u32 fill = color("pad_fill", g_colours->fill), line = color("pad_line", g_colours->line),
              sign = color("pad_sign", g_colours->sign);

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
        style.border = m_half * g_sizes->rim;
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
        Sign(Kind::PadShoulder, g_sizes->shoulder_rim, line, float(part));
        Sign(Kind::PadShoulder, g_sizes->shoulder, fill | 0xFF000000, float(part));
        Letters(text, text.size() > 1 ? g_sizes->shoulder_two_letters : g_sizes->shoulder_letter, sign);
    }
    void Stick(std::string_view text) const
    {
        Disc(line);
        Sign(Kind::PadStick, g_sizes->stick, sign);
        Letters(text, g_sizes->stick_letter, fill | 0xFF000000);
    }
    void Button(std::string_view text) const
    {
        Disc(line);
        Letters(text, text.size() > 1 ? g_sizes->two_letters : g_sizes->letter, sign);
    }
    // The left button, the right one, or the wheel between them.
    void Mouse(int button) const
    {
        const MouseSign& mouse = *g_mouse;
        Part(mouse.body, mouse.body_corner, fill, line);
        Part(mouse.middle, 0.f, line);
        if (button == MOUSE_1)
            Part(mouse.left, mouse.button_corner, sign);
        else if (button == MOUSE_2)
            Part(mouse.right, mouse.button_corner, sign);
        else
            Part(mouse.wheel, mouse.wheel_corner, sign);
    }

private:
    // A box of a part of the square, in halves of it: left, top, right, bottom.
    void Part(const Fvector4& part, float radius, u32 c, u32 rim = 0) const
    {
        SUIShapeStyle style;
        style.fill = faded(c);
        style.line = faded(rim);
        style.border = rim ? m_half * g_sizes->rim : 0.f;
        style.radius = m_half * radius;
        UIShape::Draw(Frect().set(m_centre.x + part.x * m_half * m_kx, m_centre.y + part.y * m_half,
            m_centre.x + part.z * m_half * m_kx, m_centre.y + part.w * m_half), style);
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
    const u32 green = color("pad_green", g_colours->green), red = color("pad_red", g_colours->red),
              blue = color("pad_blue", g_colours->blue), yellow = color("pad_yellow", g_colours->yellow),
              pink = color("pad_pink", g_colours->pink);

    // The places of the face buttons are the same on every gamepad, their signs are not.
    const auto face = [&](std::string_view xbox, u32 c, Kind shape, u32 shape_color, std::string_view nintendo)
    {
        if (ps)
            p.Face(shape, g_sizes->shape, shape_color);
        else if (nx)
            p.Button(nintendo);
        else
            p.Face(Kind::PadLetters, g_sizes->letter, c, word(xbox));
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
        nx ? p.Button("+") : p.Face(Kind::PadMenu, g_sizes->menu, p.sign);
        break;
    case XR_CONTROLLER_BUTTON_BACK:
        nx ? p.Button("-") : p.Face(Kind::PadView, g_sizes->view, p.sign);
        break;
    case XR_CONTROLLER_BUTTON_TOUCHPAD: p.Sign(Kind::PadTouch, 1.f, p.sign); break;

    case XR_CONTROLLER_BUTTON_DPAD_UP:
    case XR_CONTROLLER_BUTTON_DPAD_DOWN:
    case XR_CONTROLLER_BUTTON_DPAD_LEFT:
    case XR_CONTROLLER_BUTTON_DPAD_RIGHT:
        p.Sign(Kind::DPad, g_sizes->cross_rim, p.line, 1.f);
        p.Sign(Kind::DPad, g_sizes->cross, p.fill | 0xFF000000, 1.f);
        p.Sign(Kind::DPad, g_sizes->cross, p.sign, key == XR_CONTROLLER_BUTTON_DPAD_UP ? 2.f : key == XR_CONTROLLER_BUTTON_DPAD_RIGHT ? 3.f :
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

CGameFont* words_font() { return UI().Font().Find(g_words->font.c_str(), g_words->font_height); }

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
    write(name_of(key).c_str(), {left.x + size * g_words->key_edge * kx, left.y}, color("pad_sign", g_colours->sign), alpha);
}
} // namespace

float Width(int key, float size)
{
    const float kx = UI().get_current_kx();
    return is_sign(key) ? size * kx : _max(words_width(name_of(key).c_str()) + size * (g_words->key_edge * 2.f) * kx, size * kx);
}

float HintWidth(int key, pcstr text, float size)
{
    return Width(key, size) + size * g_words->gap * UI().get_current_kx() + words_width(text);
}

float DrawHint(int key, pcstr text, const Fvector2& left, float size, float alpha)
{
    const float width = Width(key, size);
    if (is_sign(key))
        Draw(key, {left.x + width * 0.5f, left.y}, size, alpha);
    else
        chip(key, left, size, alpha);
    write(text, {left.x + width + size * g_words->gap * UI().get_current_kx(), left.y},
        color("pad_words", color("pad_sign", g_colours->sign)), alpha);
    return HintWidth(key, text, size);
}

bool DrawInPlaceOf(CUIWindow& label, int key)
{
    const float size = g_words->in_place;
    Frect rect;
    label.GetAbsoluteRect(rect);
    return Draw(key, { rect.lt.x + size * 0.5f * UI().get_current_kx(), (rect.lt.y + rect.rb.y) * 0.5f }, size);
}
} // namespace UIPadGlyph
