// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UIOptionsView.h"

#include "xrCore/Tuning.h"
#include "xrEngine/xr_input.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"

#include <array>
#include <cmath>
#include <numbers>

namespace
{
// configs\engine\option_pictures.ltx
struct OptionFont
{
    shared_str font;
    float size;

    void Read(const Tuning::Section& in)
    {
        in(font, "font");
        in(size, "font_size");
    }
};
const Tuning::Table<OptionFont> g_option_font{"engine_option_pictures"};

struct OptionCrosshair
{
    float dot, from, length, width;

    void Read(const Tuning::Section& in)
    {
        in(dot, "dot");
        in(from, "from");
        in(length, "length");
        in(width, "width");
    }
};
const Tuning::Table<OptionCrosshair> g_option_crosshair{"engine_option_crosshair"};

struct OptionStick
{
    float field, stick;
    int rings, points;
    Fvector2 dot, light;
    float inner_line, outer_line;

    void Read(const Tuning::Section& in)
    {
        in(field, "field");
        in(stick, "stick");
        in(rings, "rings", 1);
        in(points, "points", 1);
        in(dot, "dot");
        in(light, "light");
        in(inner_line, "inner_line");
        in(outer_line, "outer_line");
    }
};
const Tuning::Table<OptionStick> g_option_stick{"engine_option_stick"};

// In the order they are drawn.
constexpr std::pair<int, pcstr> OptionPadButtons[] = {
    {XR_CONTROLLER_AXIS_TRIGGER_LEFT, "left_trigger"}, {XR_CONTROLLER_AXIS_TRIGGER_RIGHT, "right_trigger"},
    {XR_CONTROLLER_BUTTON_LEFTSHOULDER, "left_bumper"}, {XR_CONTROLLER_BUTTON_RIGHTSHOULDER, "right_bumper"},
    {XR_CONTROLLER_BUTTON_BACK, "back"}, {XR_CONTROLLER_BUTTON_START, "start"},
    {XR_CONTROLLER_AXIS_LEFT, "left_stick"}, {XR_CONTROLLER_AXIS_RIGHT, "right_stick"},
    {XR_CONTROLLER_BUTTON_DPAD_UP, "up"}, {XR_CONTROLLER_BUTTON_DPAD_DOWN, "down"},
    {XR_CONTROLLER_BUTTON_DPAD_LEFT, "left"}, {XR_CONTROLLER_BUTTON_DPAD_RIGHT, "right"},
    {XR_CONTROLLER_BUTTON_Y, "y"}, {XR_CONTROLLER_BUTTON_A, "a"},
    {XR_CONTROLLER_BUTTON_X, "x"}, {XR_CONTROLLER_BUTTON_B, "b"},
};

struct OptionPad
{
    Fvector2 field;
    Fvector4 grip, body;
    float grip_radius, body_radius;
    float lit_ring, lit_line, others;
    float cross, cross_line;
    Fvector buttons[std::size(OptionPadButtons)]; // their middle and their size

    void Read(const Tuning::Section& in)
    {
        in(field, "field");
        in(grip, "grip");
        in(grip_radius, "grip_radius");
        in(body, "body");
        in(body_radius, "body_radius");
        in(lit_ring, "lit_ring");
        in(lit_line, "lit_line");
        in(others, "others");
        in(cross, "cross");
        in(cross_line, "cross_line");
        const Tuning::Section places = in.beside("engine_option_pad_buttons");
        for (size_t i = 0; i < std::size(OptionPadButtons); ++i)
            places(buttons[i], OptionPadButtons[i].second);
    }
};
const Tuning::Table<OptionPad> g_option_pad{"engine_option_pad"};

struct OptionScale
{
    Ivector2 cells;
    float cell, gap, head, edge, rule;

    void Read(const Tuning::Section& in)
    {
        in(cells, "cells");
        in(cell, "cell");
        in(gap, "gap");
        in(head, "head");
        in(edge, "edge");
        in(rule, "rule");
    }
};
const Tuning::Table<OptionScale> g_option_scale{"engine_option_scale"};

struct OptionSafe
{
    float size;
    Fvector2 screen, sign;
    float line;

    void Read(const Tuning::Section& in)
    {
        in(size, "size");
        in(screen, "screen");
        in(sign, "sign");
        in(line, "line");
    }
};
const Tuning::Table<OptionSafe> g_option_safe{"engine_option_safe"};

struct OptionSubtitle
{
    std::array<Fvector2, 3> sizes; // the letters and the line, by the option
    float width, bottom, gap;
    u32 back;

    void Read(const Tuning::Section& in)
    {
        in(sizes[0], "usual");
        in(sizes[1], "large");
        in(sizes[2], "huge");
        in(width, "width");
        in(bottom, "bottom");
        in(gap, "gap");
        in(back, "back", 0, 255);
    }
};
const Tuning::Table<OptionSubtitle> g_option_subtitle{"engine_option_subtitle"};

u32 theme_colour(pcstr name, float alpha = 1.f)
{
    u32 colour = 0xFFFFFFFF;
    UITheme::Color(name, colour);
    return color_argb(u32(color_get_A(colour) * alpha), color_get_R(colour), color_get_G(colour), color_get_B(colour));
}

void draw_styled(const Frect& rect, pcstr style)
{
    if (const SUIShapeSkin* skin = UITheme::Skin(style))
        UIShape::Draw(rect, skin->looks[SUIShapeSkin::Normal]);
}

void draw_dot(const Frect& rect, u32 colour)
{
    SUIShapeStyle dot;
    dot.fill = colour;
    dot.radius = rect.height() * 0.5f;
    UIShape::Draw(rect, dot);
}

void draw_line(const Frect& rect, u32 colour)
{
    SUIShapeStyle line;
    line.fill = colour;
    line.grain = 0.f;
    UIShape::Draw(rect, line);
}

void draw_ring(const Frect& rect, u32 colour, float width)
{
    SUIShapeStyle ring;
    ring.line = colour;
    ring.border = width;
    ring.radius = rect.height() * 0.5f;
    UIShape::Draw(rect, ring);
}

void write_line(CGameFont* font, const Fvector2& centre, u32 colour, pcstr words)
{
    font->SetAligment(CGameFont::alCenter);
    font->SetColor(colour);
    font->Out(UI().ClientToScreenScaledX(centre.x), UI().ClientToScreenScaledY(centre.y) - font->CurrentHeight_() * 0.5f, "%s", words);
}
} // namespace

CUIOptionsView::CUIOptionsView() : CUIWindow("options_view"), m_stick(xr_new<CUIShape>())
{
    m_stick->SetAutoDelete(true);
    m_stick->Show(false);
    AttachChild(m_stick);
}

void CUIOptionsView::Look(pcstr kind)
{
    const auto found = std::ranges::find_if(Names, [kind](pcstr name) { return 0 == xr_strcmp(name, kind); });
    m_kind = found == std::end(Names) ? Kind::None : Kind(found - std::begin(Names));
    m_stick->Show(m_kind == Kind::Stick);
    for (CUIWindow* over = GetParent(); over; over = over->GetParent())
        if (auto* const dialog = smart_cast<CUIDialogWnd*>(over))
            dialog->WatchSticks(m_kind == Kind::Stick);
    m_pad_there = pInput->IsControllerAvailable();
    StayAwake(m_kind == Kind::Stick || m_kind == Kind::Pad);
}

void CUIOptionsView::Set(pcstr name, float value)
{
    const auto it = std::ranges::find_if(m_values, [name](const auto& known) { return known.first == name; });
    if (it == m_values.end())
        m_values.emplace_back(name, value);
    else if (!fsimilar(it->second, value))
        it->second = value;
    else
        return;
    Stale();
}

float CUIOptionsView::Value(pcstr name, float otherwise) const
{
    const auto it = std::ranges::find_if(m_values, [name](const auto& known) { return known.first == name; });
    return it == m_values.end() ? otherwise : it->second;
}

Frect CUIOptionsView::Round(const Fvector2& off, const Fvector2& size) const
{
    const float kx = UI().get_current_kx();
    const Fvector2 centre = GetAbsoluteCenterPos();
    const float x = centre.x + off.x * kx, y = centre.y + off.y;
    return Frect().set(x - size.x * 0.5f * kx, y - size.y * 0.5f, x + size.x * 0.5f * kx, y + size.y * 0.5f);
}

void CUIOptionsView::Update()
{
    CUIWindow::Update();

    if (m_kind == Kind::Pad)
        Change(m_pad_there, pInput->IsControllerAvailable());
    if (m_kind != Kind::Stick)
        return;

    // The right one: the left goes on through the rows. What the inner dead zone swallows is the middle.
    const ControllerAxisState& held = pInput->iGetAsyncControllerState().axis.right;
    Fvector2 at{};
    if (held.magnitude > 0.f)
    {
        const float inner = Value("inner", 0.f), outer = Value("outer", 1.f);
        const float raw = (inner + held.magnitude * (outer - inner)) / held.magnitude;
        at.set(held.x * raw, held.y * raw);
    }
    const float size = g_option_stick->stick;
    const float kx = UI().get_current_kx();
    const float field = _min(GetWidth() / kx, GetHeight()) * g_option_stick->field * 0.5f;
    m_stick->SetWndRect(Frect().set(GetWidth() * 0.5f + (at.x * field - size * 0.5f) * kx, GetHeight() * 0.5f + at.y * field - size * 0.5f,
        GetWidth() * 0.5f + (at.x * field + size * 0.5f) * kx, GetHeight() * 0.5f + at.y * field + size * 0.5f));
    SUIShapeStyle dot;
    dot.fill = theme_colour("text");
    dot.radius = size * 0.5f;
    m_stick->style = dot;
}

void CUIOptionsView::Draw()
{
    if (m_kind != Kind::None)
    {
        Frect rect;
        GetAbsoluteRect(rect);
        draw_styled(rect, "case");
    }
    switch (m_kind)
    {
    case Kind::None: break;
    case Kind::Crosshair: DrawCrosshair(); break;
    case Kind::Stick: DrawStick(); break;
    case Kind::Pad: DrawPad(); break;
    case Kind::Scale: DrawScale(); break;
    case Kind::Safe: DrawSafe(); break;
    case Kind::Subtitle: DrawSubtitle(); break;
    }
    CUIWindow::Draw();
}

// strokes, dot: 0 or 1.
void CUIOptionsView::DrawCrosshair() const
{
    const auto& [middle, from, length, width] = *g_option_crosshair;
    const u32 colour = theme_colour("text");
    if (Value("dot", 0.f) > 0.f)
        draw_dot(Round({}, { middle, middle }), colour);
    if (Value("strokes", 0.f) <= 0.f)
        return;
    for (const float way : { -1.f, 1.f })
    {
        draw_line(Round({ way * (from + length * 0.5f), 0.f }, { length, width }), colour);
        draw_line(Round({ 0.f, way * (from + length * 0.5f) }, { width, length }), colour);
    }
}

// inner, outer: the dead zones; curve. Every point of the field is as bright as the view turns fast there.
void CUIOptionsView::DrawStick() const
{
    const float inner = Value("inner", 0.f), outer = Value("outer", 1.f), curve = Value("curve", 1.f);
    const OptionStick& look = *g_option_stick;
    const float field = _min(GetWidth() / UI().get_current_kx(), GetHeight()) * look.field;
    const u32 light = theme_colour("accent");

    for (int ring = 1; ring <= look.rings; ++ring)
    {
        const float reach = float(ring) / look.rings;
        const float speed = std::pow(clampr((reach - inner) / _max(outer - inner, 0.01f), 0.f, 1.f), curve);
        const int points = ring * look.points;
        const float size = look.dot.x + look.dot.y * speed;
        for (int point = 0; point < points; ++point)
        {
            const float angle = 2.f * std::numbers::pi_v<float> * float(point) / float(points);
            draw_dot(Round({ std::cos(angle) * reach * field * 0.5f, std::sin(angle) * reach * field * 0.5f }, { size, size }),
                color_argb(u32(look.light.x + look.light.y * speed), color_get_R(light), color_get_G(light), color_get_B(light)));
        }
    }
    if (inner > 0.f)
        draw_ring(Round({}, { field * inner, field * inner }), theme_colour("bad"), look.inner_line);
    if (outer < 1.f)
        draw_ring(Round({}, { field * outer, field * outer }), theme_colour("accent_dim"), look.outer_line);
}

// lit: the button of the row.
void CUIOptionsView::DrawPad() const
{
    const OptionPad& look = *g_option_pad;
    const float unit = _min(GetWidth() / UI().get_current_kx() / look.field.x, GetHeight() / look.field.y);
    const auto piece = [&](float x, float y, float w, float h, float radius)
    {
        SUIShapeStyle body;
        body.fill = theme_colour("plate");
        body.radius = radius * unit;
        UIShape::Draw(Round({ x * unit, y * unit }, { w * unit, h * unit }), body);
    };
    piece(-look.grip.x, look.grip.y, look.grip.z, look.grip.w, look.grip_radius);
    piece(look.grip.x, look.grip.y, look.grip.z, look.grip.w, look.grip_radius);
    piece(look.body.x, look.body.y, look.body.z, look.body.w, look.body_radius);

    // A stick that is pressed is the stick.
    int lit = iFloor(Value("lit", 0.f));
    if (lit == XR_CONTROLLER_BUTTON_LEFTSTICK)
        lit = XR_CONTROLLER_AXIS_LEFT;
    else if (lit == XR_CONTROLLER_BUTTON_RIGHTSTICK)
        lit = XR_CONTROLLER_AXIS_RIGHT;
    for (size_t i = 0; i < std::size(OptionPadButtons); ++i)
    {
        const int key = OptionPadButtons[i].first;
        const auto& [x, y, size] = look.buttons[i];
        const Frect place = Round({ x * unit, y * unit }, { size * unit, size * unit });
        Fvector2 centre;
        place.getcenter(centre);
        if (key == lit)
        {
            const float ring = size * unit * look.lit_ring;
            draw_ring(Round({ x * unit, y * unit }, { ring, ring }), theme_colour("accent"), look.lit_line);
        }
        UIPadGlyph::Draw(key, centre, size * unit, !lit || key == lit ? 1.f : look.others);
    }

    if (!m_pad_there)
    {
        SUIShapeStyle cross;
        cross.kind = SUIShapeStyle::Kind::Cross;
        cross.fill = theme_colour("bad");
        cross.border = look.cross_line;
        UIShape::Draw(Round({}, { look.cross * unit, look.cross * unit }), cross);
    }
}

// percent: the interface at the size asked for, as large as it will be: a corner of the backpack.
void CUIOptionsView::DrawScale() const
{
    const float scale = Value("percent", 100.f) * 0.01f * 768.f / 1080.f;
    const auto& [cells, cell, gap, head, edge, rule] = *g_option_scale;
    const float side = cell * float(cells.x) + gap * float(cells.x - 1) + edge * 2.f;
    const Fvector2 size{ side * scale, (head + cell * float(cells.y) + gap * float(cells.y - 1) + edge * 2.f) * scale };
    draw_styled(Round({}, size), "case");
    const float top = -size.y * 0.5f + (head + edge) * scale, left = -size.x * 0.5f + edge * scale;
    draw_styled(Round({ 0.f, -size.y * 0.5f + head * scale }, { size.x - edge * 2.f * scale, rule }), "rule");
    for (int row = 0; row < cells.y; ++row)
    {
        for (int column = 0; column < cells.x; ++column)
        {
            draw_styled(Round({ left + ((cell + gap) * float(column) + cell * 0.5f) * scale, top + ((cell + gap) * float(row) + cell * 0.5f) * scale },
                { cell * scale, cell * scale }), "slot");
        }
    }
    Fvector2 title = GetAbsoluteCenterPos();
    title.y += -size.y * 0.5f + head * scale * 0.5f;
    CGameFont* font = UI().Font().Find(g_option_font->font.c_str(), g_option_font->size);
    write_line(font, title, theme_colour("text"), StringTable().translate("kb_inventory").c_str());
}

// percent: how far from the edges of the screen the game's signs stand.
void CUIOptionsView::DrawSafe() const
{
    const float kx = UI().get_current_kx();
    const OptionSafe& look = *g_option_safe;
    const float wide = _min(GetWidth() / kx, GetHeight() * look.screen.x / look.screen.y) * look.size;
    const Fvector2 screen{ wide, wide * look.screen.y / look.screen.x };
    const float share = Value("percent", 0.f) * 0.01f;
    const Fvector2 safe{ screen.x * (1.f - 2.f * share), screen.y * (1.f - 2.f * share) };
    draw_styled(Round({}, screen), "net");

    // the corners the signs of the game stand in
    const Fvector2 sign{ wide * look.sign.x, wide * look.sign.y };
    const u32 light = theme_colour("accent");
    for (const float x : { -1.f, 1.f })
    {
        for (const float y : { -1.f, 1.f })
        {
            const Fvector2 corner{ x * safe.x * 0.5f, y * safe.y * 0.5f };
            draw_line(Round({ corner.x - x * sign.x * 0.5f, corner.y }, { sign.x, look.line }), light);
            draw_line(Round({ corner.x, corner.y - y * sign.y * 0.5f }, { look.line, sign.y }), light);
        }
    }
}

// speech, sounds, back: 0 or 1; large: 0 to 2.
void CUIOptionsView::DrawSubtitle() const
{
    const OptionSubtitle& look = *g_option_subtitle;
    const auto& [letters, line] = look.sizes[std::clamp(int(Value("large", 0.f)), 0, 2)];
    CGameFont* font = UI().Font().Find(g_option_font->font.c_str(), letters);
    const auto say = [&](float y, pcstr words, pcstr colour)
    {
        if (Value("back", 0.f) > 0.f)
            draw_line(Round({ 0.f, y }, { GetWidth() / UI().get_current_kx() * look.width, line }), color_rgba(0, 0, 0, look.back));
        Fvector2 at = GetAbsoluteCenterPos();
        at.y += y;
        write_line(font, at, theme_colour(colour), StringTable().translate(words).c_str());
    };
    const float bottom = GetHeight() * look.bottom;
    if (Value("speech", 0.f) > 0.f)
        say(bottom, "st_opt_sample_speech", "text");
    if (Value("sounds", 0.f) > 0.f)
        say(bottom - line - look.gap, "st_opt_sample_sound", "text_dim");
}
