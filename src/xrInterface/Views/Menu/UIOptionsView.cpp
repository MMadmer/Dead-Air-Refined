// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UIOptionsView.h"

#include "xrEngine/xr_input.h"
#include "xrInterface/Model/Options.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/Static/UIShape.h"

#include <cmath>
#include <numbers>

namespace
{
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
    StayAwake(SeesLevel());
}

bool CUIOptionsView::SeesLevel() const { return m_kind == Kind::World || m_kind == Kind::Crosshair; }

void CUIOptionsView::Look(pcstr kind)
{
    const auto found = std::ranges::find_if(Names, [kind](pcstr name) { return 0 == xr_strcmp(name, kind); });
    m_kind = found == std::end(Names) ? Kind::World : Kind(found - std::begin(Names));
    m_stick->Show(m_kind == Kind::Stick);
    for (CUIWindow* over = GetParent(); over; over = over->GetParent())
        if (auto* const dialog = smart_cast<CUIDialogWnd*>(over))
            dialog->WatchSticks(m_kind == Kind::Stick);
    m_pad_there = pInput->IsControllerAvailable();
    StayAwake(m_kind == Kind::Stick || m_kind == Kind::Pad || SeesLevel());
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

    if (SeesLevel())
        ui::options().level_seen = Device.dwFrame;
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
    constexpr float size = 11.f;
    const float kx = UI().get_current_kx();
    const float field = _min(GetWidth() / kx, GetHeight()) * 0.42f;
    m_stick->SetWndRect(Frect().set(GetWidth() * 0.5f + (at.x * field - size * 0.5f) * kx, GetHeight() * 0.5f + at.y * field - size * 0.5f,
        GetWidth() * 0.5f + (at.x * field + size * 0.5f) * kx, GetHeight() * 0.5f + at.y * field + size * 0.5f));
    SUIShapeStyle dot;
    dot.fill = theme_colour("text");
    dot.radius = size * 0.5f;
    m_stick->style = dot;
}

void CUIOptionsView::Draw()
{
    if (m_kind != Kind::World && m_kind != Kind::Crosshair)
    {
        Frect rect;
        GetAbsoluteRect(rect);
        draw_styled(rect, "inset");
    }
    switch (m_kind)
    {
    case Kind::World: break;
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
    const u32 colour = theme_colour("text");
    if (Value("dot", 0.f) > 0.f)
        draw_dot(Round({}, { 3.f, 3.f }), colour);
    if (Value("strokes", 0.f) <= 0.f)
        return;
    constexpr float from = 9.f, length = 9.f, width = 1.4f;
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
    const float field = _min(GetWidth() / UI().get_current_kx(), GetHeight()) * 0.84f;
    const u32 light = theme_colour("accent");

    constexpr int rings = 14, step = 4;
    for (int ring = 1; ring <= rings; ++ring)
    {
        const float reach = float(ring) / rings;
        const float speed = std::pow(clampr((reach - inner) / _max(outer - inner, 0.01f), 0.f, 1.f), curve);
        const int points = ring * step;
        const float size = 1.6f + 2.2f * speed;
        for (int point = 0; point < points; ++point)
        {
            const float angle = 2.f * std::numbers::pi_v<float> * float(point) / float(points);
            draw_dot(Round({ std::cos(angle) * reach * field * 0.5f, std::sin(angle) * reach * field * 0.5f }, { size, size }),
                color_argb(u32(36.f + 210.f * speed), color_get_R(light), color_get_G(light), color_get_B(light)));
        }
    }
    if (inner > 0.f)
        draw_ring(Round({}, { field * inner, field * inner }), theme_colour("bad"), 1.4f);
    if (outer < 1.f)
        draw_ring(Round({}, { field * outer, field * outer }), theme_colour("accent_dim"), 1.f);
}

// lit: the button of the row.
void CUIOptionsView::DrawPad() const
{
    const float unit = _min(GetWidth() / UI().get_current_kx() / 460.f, GetHeight() / 300.f);
    const auto piece = [&](float x, float y, float w, float h, float radius)
    {
        SUIShapeStyle body;
        body.fill = theme_colour("plate");
        body.radius = radius * unit;
        UIShape::Draw(Round({ x * unit, y * unit }, { w * unit, h * unit }), body);
    };
    piece(-118.f, 38.f, 92.f, 170.f, 46.f);
    piece(118.f, 38.f, 92.f, 170.f, 46.f);
    piece(0.f, -8.f, 328.f, 132.f, 58.f);

    struct
    {
        int key;
        float x, y, size;
    } constexpr buttons[] = {
        { XR_CONTROLLER_AXIS_TRIGGER_LEFT, -118.f, -128.f, 34.f }, { XR_CONTROLLER_AXIS_TRIGGER_RIGHT, 118.f, -128.f, 34.f },
        { XR_CONTROLLER_BUTTON_LEFTSHOULDER, -118.f, -92.f, 32.f }, { XR_CONTROLLER_BUTTON_RIGHTSHOULDER, 118.f, -92.f, 32.f },
        { XR_CONTROLLER_BUTTON_BACK, -34.f, -30.f, 22.f }, { XR_CONTROLLER_BUTTON_START, 34.f, -30.f, 22.f },
        { XR_CONTROLLER_AXIS_LEFT, -106.f, -28.f, 52.f }, { XR_CONTROLLER_AXIS_RIGHT, 52.f, 28.f, 52.f },
        { XR_CONTROLLER_BUTTON_DPAD_UP, -52.f, 12.f, 24.f }, { XR_CONTROLLER_BUTTON_DPAD_DOWN, -52.f, 48.f, 24.f },
        { XR_CONTROLLER_BUTTON_DPAD_LEFT, -72.f, 30.f, 24.f }, { XR_CONTROLLER_BUTTON_DPAD_RIGHT, -32.f, 30.f, 24.f },
        { XR_CONTROLLER_BUTTON_Y, 106.f, -56.f, 26.f }, { XR_CONTROLLER_BUTTON_A, 106.f, 0.f, 26.f },
        { XR_CONTROLLER_BUTTON_X, 78.f, -28.f, 26.f }, { XR_CONTROLLER_BUTTON_B, 134.f, -28.f, 26.f },
    };
    // A stick that is pressed is the stick.
    int lit = iFloor(Value("lit", 0.f));
    if (lit == XR_CONTROLLER_BUTTON_LEFTSTICK)
        lit = XR_CONTROLLER_AXIS_LEFT;
    else if (lit == XR_CONTROLLER_BUTTON_RIGHTSTICK)
        lit = XR_CONTROLLER_AXIS_RIGHT;
    for (const auto& [key, x, y, size] : buttons)
    {
        const Frect place = Round({ x * unit, y * unit }, { size * unit, size * unit });
        Fvector2 centre;
        place.getcenter(centre);
        if (key == lit)
            draw_ring(Round({ x * unit, y * unit }, { size * unit * 1.35f, size * unit * 1.35f }), theme_colour("accent"), 1.6f);
        UIPadGlyph::Draw(key, centre, size * unit, !lit || key == lit ? 1.f : 0.45f);
    }

    if (!m_pad_there)
    {
        SUIShapeStyle cross;
        cross.kind = SUIShapeStyle::Kind::Cross;
        cross.fill = theme_colour("bad");
        cross.border = 3.f;
        UIShape::Draw(Round({}, { 74.f * unit, 74.f * unit }), cross);
    }
}

// percent: the interface at the size asked for, as large as it will be: a corner of the backpack.
void CUIOptionsView::DrawScale() const
{
    const float scale = Value("percent", 100.f) * 0.01f * 768.f / 1080.f;
    constexpr float cell = 58.f, gap = 2.f, head = 58.f, edge = 14.f;
    const float side = cell * 5.f + gap * 4.f + edge * 2.f;
    const Fvector2 size{ side * scale, (head + cell * 4.f + gap * 3.f + edge * 2.f) * scale };
    draw_styled(Round({}, size), "case");
    const float top = -size.y * 0.5f + (head + edge) * scale, left = -size.x * 0.5f + edge * scale;
    draw_styled(Round({ 0.f, -size.y * 0.5f + head * scale }, { size.x - edge * 2.f * scale, 1.f }), "rule");
    for (int row = 0; row < 4; ++row)
    {
        for (int column = 0; column < 5; ++column)
        {
            draw_styled(Round({ left + ((cell + gap) * float(column) + cell * 0.5f) * scale, top + ((cell + gap) * float(row) + cell * 0.5f) * scale },
                { cell * scale, cell * scale }), "slot");
        }
    }
    Fvector2 title = GetAbsoluteCenterPos();
    title.y += -size.y * 0.5f + head * scale * 0.5f;
    CGameFont* font = UI().Font().Find("letterica18", 14.93f);
    write_line(font, title, theme_colour("text"), StringTable().translate("kb_inventory").c_str());
}

// percent: how far from the edges of the screen the game's signs stand.
void CUIOptionsView::DrawSafe() const
{
    const float kx = UI().get_current_kx();
    const float wide = _min(GetWidth() / kx, GetHeight() * 16.f / 9.f) * 0.86f;
    const Fvector2 screen{ wide, wide * 9.f / 16.f };
    const float share = Value("percent", 0.f) * 0.01f;
    const Fvector2 safe{ screen.x * (1.f - 2.f * share), screen.y * (1.f - 2.f * share) };
    draw_styled(Round({}, screen), "net");

    // the corners the signs of the game stand in
    const Fvector2 sign{ wide * 0.15f, wide * 0.05f };
    const u32 light = theme_colour("accent");
    for (const float x : { -1.f, 1.f })
    {
        for (const float y : { -1.f, 1.f })
        {
            const Fvector2 corner{ x * safe.x * 0.5f, y * safe.y * 0.5f };
            draw_line(Round({ corner.x - x * sign.x * 0.5f, corner.y }, { sign.x, 2.f }), light);
            draw_line(Round({ corner.x, corner.y - y * sign.y * 0.5f }, { 2.f, sign.y }), light);
        }
    }
}

// speech, sounds, back: 0 or 1; large: 0 to 2.
void CUIOptionsView::DrawSubtitle() const
{
    // those of the captions, ui_custom_msgs.xml
    static constexpr std::pair<float, float> sizes[] = { { 15.64f, 22.f }, { 21.33f, 34.f }, { 28.44f, 44.f } };
    const auto& [letters, line] = sizes[std::clamp(int(Value("large", 0.f)), 0, 2)];
    CGameFont* font = UI().Font().Find("letterica18", letters);
    const auto say = [&](float y, pcstr words, pcstr colour)
    {
        if (Value("back", 0.f) > 0.f)
            draw_line(Round({ 0.f, y }, { GetWidth() / UI().get_current_kx() * 0.9f, line }), color_rgba(0, 0, 0, 150));
        Fvector2 at = GetAbsoluteCenterPos();
        at.y += y;
        write_line(font, at, theme_colour(colour), StringTable().translate(words).c_str());
    };
    const float bottom = GetHeight() * 0.28f;
    if (Value("speech", 0.f) > 0.f)
        say(bottom, "st_opt_sample_speech", "text");
    if (Value("sounds", 0.f) > 0.f)
        say(bottom - line - 4.f, "st_opt_sample_sound", "text_dim");
}
