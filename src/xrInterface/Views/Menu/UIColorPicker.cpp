// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UIColorPicker.h"

#include "xrCore/Tuning.h"
#include "xrEngine/xr_input.h"
#include "xrUICore/StickStep.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_focus.h"

#include <cmath>

namespace
{
// configs\engine\interface_colours.ltx
struct PickerLook
{
    float tick_every, tick, tick_margin, runner;
    Fvector2 step, grey;
    float pad_step;
    float rim, rim_lit;
    float mark, mark_taken, mark_dark, mark_light;
    u32 mark_dark_alpha;
    float wrong;

    void Read(const Tuning::Section& in)
    {
        in(tick_every, "tick_every", EPS);
        in(tick, "tick");
        in(tick_margin, "tick_margin");
        in(runner, "runner");
        in(step, "step");
        in(grey, "grey");
        in(pad_step, "pad_step");
        in(rim, "rim");
        in(rim_lit, "rim_lit");
        in(mark, "mark");
        in(mark_taken, "mark_taken");
        in(mark_dark, "mark_dark");
        in(mark_light, "mark_light");
        in(mark_dark_alpha, "mark_dark_alpha", 0, 255);
        in(wrong, "wrong");
    }
};
const Tuning::Table<PickerLook> g_picker_look{"engine_interface_colours_picker"};

float to_linear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
float to_srgb(float c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.f / 2.4f) - 0.055f; }

u32 rgb_of(float r, float g, float b)
{
    const auto byte = [](float v) { return u32(iFloor(std::clamp(v, 0.f, 1.f) * 255.f + .5f)); };
    return color_rgba(byte(r), byte(g), byte(b), 255);
}

template <class Turn>
u32 each_of(u32 color, Turn&& turn)
{
    return rgb_of(turn(color_get_R(color) / 255.f), turn(color_get_G(color) / 255.f), turn(color_get_B(color) / 255.f));
}

u32 hsv_of(float h, float s, float v)
{
    h = (h - std::floor(h)) * 6.f;
    const float f = h - std::floor(h);
    const float p = v * (1.f - s), q = v * (1.f - s * f), t = v * (1.f - s * (1.f - f));
    switch (int(h) % 6)
    {
    case 0: return rgb_of(v, t, p);
    case 1: return rgb_of(q, v, p);
    case 2: return rgb_of(p, v, t);
    case 3: return rgb_of(p, q, v);
    case 4: return rgb_of(t, p, v);
    default: return rgb_of(v, p, q);
    }
}

struct SColorRow
{
    pcstr node;
    float most; // what the field shows at the end of the scale
};
constexpr SColorRow color_rows[] = { { "row_h", 360.f }, { "row_s", 100.f }, { "row_v", 100.f }, { "row_r", 255.f },
    { "row_g", 255.f }, { "row_b", 255.f } };
} // namespace

CUIColorScale::CUIColorScale() : CUIWindow("CUIColorScale") { UI().Focus().RegisterFocusable(this); }
CUIColorScale::~CUIColorScale() { UI().Focus().UnregisterFocusable(this); }

void CUIColorScale::Move(float at)
{
    at = std::clamp(at, 0.f, 1.f);
    if (fsimilar(at, m_at))
        return;
    m_at = at;
    if (moved)
        moved(at);
}

void CUIColorScale::Release()
{
    if (!m_held)
        return;
    m_held = false;
    if (GetParent())
        GetParent()->SetCapture(this, false);
}

void CUIColorScale::Update()
{
    CUIWindow::Update();
    if (m_held && !pInput->iGetAsyncKeyState(MOUSE_1) && !pInput->IsCurrentInputTypeController())
        Release();
}

bool CUIColorScale::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    switch (mouse_action)
    {
    case WINDOW_LBUTTON_DOWN:
    case WINDOW_LBUTTON_DB_CLICK:
        if (UI().Focus().Stepping())
            return true;
        m_held = true;
        if (GetParent())
            GetParent()->SetCapture(this, true);
        Move(x / GetWidth());
        return true;
    case WINDOW_MOUSE_MOVE:
        if (!m_held)
            break;
        Move(x / GetWidth());
        return true;
    case WINDOW_LBUTTON_UP:
        if (!m_held)
            break;
        Release();
        return true;
    case WINDOW_MOUSE_WHEEL_UP:
    case WINDOW_MOUSE_WHEEL_DOWN:
        if (!TakesWheel())
            break;
        Move(m_at + (mouse_action == WINDOW_MOUSE_WHEEL_UP ? -step : step));
        return true;
    default: break;
    }
    return CUIWindow::OnMouseAction(x, y, mouse_action);
}

bool CUIColorScale::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (CursorOverWindow() && keyboard_action != WINDOW_KEY_RELEASED)
    {
        const EGameActions action = GetBindedAction(dik, EKeyContext::UI);
        if (action == kUI_MOVE_LEFT || action == kUI_MOVE_RIGHT)
        {
            Move(m_at + (action == kUI_MOVE_LEFT ? -step : step));
            return true;
        }
    }
    return CUIWindow::OnKeyboardAction(dik, keyboard_action);
}

bool CUIColorScale::OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action)
{
    if (controller_action == WINDOW_KEY_PRESSED && CursorOverWindow() && IsBinded(kUI_MOVE, axis, EKeyContext::UI) &&
        std::abs(state.x) > ui::g_stick_step->along && std::abs(state.y) < ui::g_stick_step->across)
    {
        Move(m_at + (state.x < 0.f ? -step : step));
        return true;
    }
    return CUIWindow::OnControllerAction(axis, state, controller_action);
}

void CUIColorScale::Draw()
{
    Frect rect;
    GetAbsoluteRect(rect);
    const float kx = UI().get_current_kx();
    const float every = g_picker_look->tick_every, wide = g_picker_look->tick, margin = g_picker_look->tick_margin;
    const int ticks = _max(2, iFloor(rect.width() / (every * kx)));
    const float room = rect.width() / float(ticks);
    for (int i = 0; i < ticks && colour; ++i)
    {
        SUIShapeStyle tick;
        tick.fill = colour(float(i) / float(ticks - 1));
        tick.grain = 0.f;
        const float from = rect.lt.x + room * float(i);
        UIShape::Draw(Frect().set(from, rect.lt.y + margin, from + wide * kx, rect.rb.y - margin), tick);
    }
    if (const SUIShapeSkin* skin = UITheme::Skin("slider_runner"))
    {
        const float half = rect.height() * g_picker_look->runner * kx;
        const float x = rect.lt.x + half + m_at * (rect.width() - half * 2.f);
        UIShape::Draw(Frect().set(x - half, rect.lt.y, x + half, rect.rb.y),
            skin->looks[m_bCursorOverWindow ? SUIShapeSkin::Highlight : SUIShapeSkin::Normal]);
    }
    CUIWindow::Draw();
}

CUIColorWheel::CUIColorWheel() : CUIWindow("CUIColorWheel") { UI().Focus().RegisterFocusable(this); }
CUIColorWheel::~CUIColorWheel() { UI().Focus().UnregisterFocusable(this); }

void CUIColorWheel::Put(float hue, float saturation)
{
    m_mark = { std::cos(hue * PI_MUL_2) * saturation, -std::sin(hue * PI_MUL_2) * saturation };
    Stale();
}

void CUIColorWheel::Point(Fvector2 at)
{
    if (const float away = at.magnitude(); away > 1.f)
        at.div(away);
    if (at.similar(m_mark, EPS))
        return;
    m_mark = at;
    Stale();
    const float hue = std::atan2(-at.y, at.x) / PI_MUL_2;
    if (moved)
        moved(hue - std::floor(hue), at.magnitude());
}

void CUIColorWheel::Take(bool taken)
{
    if (m_taken == taken)
        return;
    m_taken = taken;
    StayAwake(taken);
    if (GetParent())
        GetParent()->SetKeyboardCapture(this, taken);
    Stale();
}

void CUIColorWheel::Release()
{
    Take(false);
    if (std::exchange(m_held, false) && GetParent())
        GetParent()->SetCapture(this, false);
}

void CUIColorWheel::Update()
{
    CUIWindow::Update();
    if ((m_held && !pInput->iGetAsyncKeyState(MOUSE_1)) || (m_taken && !UI().Focus().Stepping()))
        Release();
}

bool CUIColorWheel::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    const Fvector2 at{ x / GetWidth() * 2.f - 1.f, y / GetHeight() * 2.f - 1.f };
    switch (mouse_action)
    {
    case WINDOW_LBUTTON_DOWN:
    case WINDOW_LBUTTON_DB_CLICK:
        if (UI().Focus().Stepping())
        {
            Take(true);
            return true;
        }
        if (at.magnitude() > 1.f)
            break;
        m_held = true;
        if (GetParent())
            GetParent()->SetCapture(this, true);
        Point(at);
        return true;
    case WINDOW_MOUSE_MOVE:
        if (!m_held)
            break;
        Point(at);
        return true;
    case WINDOW_LBUTTON_UP:
        if (!m_held)
            break;
        Release();
        return true;
    default: break;
    }
    return CUIWindow::OnMouseAction(x, y, mouse_action);
}

bool CUIColorWheel::OnKeyboardAction(int dik, EUIMessages keyboard_action)
{
    if (!m_taken || keyboard_action != WINDOW_KEY_PRESSED)
        return false;
    switch (GetBindedAction(dik, EKeyContext::UI))
    {
    case kUI_MOVE_LEFT:
    case kUI_MOVE_RIGHT:
    case kUI_MOVE_UP:
    case kUI_MOVE_DOWN: return false; // they come back as steps
    case kUI_ACCEPT:
    case kUI_BACK: Take(false); return true;
    default: Take(false); return dik == SDL_SCANCODE_ESCAPE || dik == SDL_SCANCODE_KP_ENTER;
    }
}

bool CUIColorWheel::OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action)
{
    if (!m_taken)
        return false;
    if (controller_action == WINDOW_KEY_PRESSED && IsBinded(kUI_MOVE, axis, EKeyContext::UI))
    {
        const float step = g_picker_look->pad_step;
        Point({ m_mark.x + state.x * step, m_mark.y + state.y * step });
    }
    else if (controller_action == WINDOW_KEY_HOLD && IsBinded(kUI_MOVE_SECONDARY, axis, EKeyContext::UI))
        Point({ m_mark.x + state.x * Device.fTimeDeltaUnscaled, m_mark.y + state.y * Device.fTimeDeltaUnscaled });
    return true;
}

void CUIColorWheel::Draw()
{
    Frect rect;
    GetAbsoluteRect(rect);
    SUIShapeStyle disc;
    disc.kind = SUIShapeStyle::Kind::HueWheel;
    disc.fill = 0xFFFFFFFF;
    disc.fraction = 1.f;
    UIShape::Draw(rect, disc);

    SUIShapeStyle rim;
    rim.radius = rect.height() * 0.5f;
    rim.border = m_taken || m_bCursorOverWindow ? g_picker_look->rim_lit : g_picker_look->rim;
    UITheme::Color(m_taken ? "accent" : m_bCursorOverWindow ? "text" : "panel_edge", rim.line);
    UIShape::Draw(rect, rim);

    // A light ring in a dark one is seen on any colour.
    const float half = m_taken ? g_picker_look->mark_taken : g_picker_look->mark, kx = UI().get_current_kx();
    const Fvector2 at{ (rect.lt.x + rect.rb.x + m_mark.x * rect.width()) * 0.5f, (rect.lt.y + rect.rb.y + m_mark.y * rect.height()) * 0.5f };
    const Frect ring = Frect().set(at.x - half * kx, at.y - half, at.x + half * kx, at.y + half);
    for (const auto& [line, border] : { std::pair{ color_rgba(0, 0, 0, g_picker_look->mark_dark_alpha), g_picker_look->mark_dark },
             std::pair{ color_rgba(255, 255, 255, 255), g_picker_look->mark_light } })
    {
        SUIShapeStyle mark;
        mark.radius = half;
        mark.line = line;
        mark.border = border;
        UIShape::Draw(ring, mark);
    }
    CUIWindow::Draw();
}

CUIColorPicker::CUIColorPicker() : CUIWindow("CUIColorPicker") {}

void CUIColorPicker::InitPicker(CUIXml& xml, pcstr path)
{
    CUIXmlInit::InitWindow(xml, path, 0, this);
    string256 node;
    const auto at = [&](pcstr part) { return strconcat(node, path, ":", part); };
    m_old = UIHelper::CreateShape(xml, at("old"), this);
    m_new = UIHelper::CreateShape(xml, at("new"), this);
    m_wheel = xr_new<CUIColorWheel>();
    m_wheel->SetAutoDelete(true);
    AttachChild(m_wheel);
    CUIXmlInit::InitWindow(xml, at("wheel"), 0, m_wheel);
    m_wheel->moved = [this](float hue, float saturation)
    {
        // in the very middle there is no hue: the last one stays
        if (saturation > 0.f)
            m_h = _min(hue, 0.9999f);
        m_s = saturation;
        Changed();
    };
    for (u8 i = 0; i < RowCount; ++i)
    {
        string256 row;
        strconcat(row, path, ":", color_rows[i].node);
        UIHelper::CreateStatic(xml, strconcat(node, row, ":caption"), this, false);
        CUIColorScale* scale = m_scales[i] = xr_new<CUIColorScale>();
        scale->SetAutoDelete(true);
        AttachChild(scale);
        CUIXmlInit::InitWindow(xml, strconcat(node, row, ":track"), 0, scale);
        scale->step = 1.f / color_rows[i].most * (i < RowR ? g_picker_look->step.x : g_picker_look->step.y);
        scale->colour = [this, i](float along) { return With(i, along); };
        scale->moved = [this, i](float along)
        {
            Set(i, along);
            Changed();
        };
        m_fields[i] = UIHelper::CreateEditBox(xml, strconcat(node, row, ":field"), this);
    }
    UIHelper::CreateStatic(xml, at("hex_srgb:caption"), this, false);
    m_hexSrgb = UIHelper::CreateEditBox(xml, at("hex_srgb:field"), this);
    UIHelper::CreateStatic(xml, at("hex_linear:caption"), this, false);
    m_hexLinear = UIHelper::CreateEditBox(xml, at("hex_linear:field"), this);
    Refresh();
}

u32 CUIColorPicker::Color() const { return hsv_of(m_h, m_s, m_v); }

u32 CUIColorPicker::With(u8 row, float at) const
{
    const u32 color = Color();
    switch (row)
    {
    // the hue of a grey is seen too
    case RowH: return hsv_of(_min(at, 0.9999f), _max(m_s, g_picker_look->grey.x), _max(m_v, g_picker_look->grey.y));
    case RowS: return hsv_of(m_h, at, m_v);
    case RowV: return hsv_of(m_h, m_s, at);
    case RowR: return rgb_of(at, color_get_G(color) / 255.f, color_get_B(color) / 255.f);
    case RowG: return rgb_of(color_get_R(color) / 255.f, at, color_get_B(color) / 255.f);
    default: return rgb_of(color_get_R(color) / 255.f, color_get_G(color) / 255.f, at);
    }
}

float CUIColorPicker::At(u8 row) const
{
    const u32 color = Color();
    switch (row)
    {
    case RowH: return m_h;
    case RowS: return m_s;
    case RowV: return m_v;
    case RowR: return color_get_R(color) / 255.f;
    case RowG: return color_get_G(color) / 255.f;
    default: return color_get_B(color) / 255.f;
    }
}

void CUIColorPicker::Set(u8 row, float at)
{
    switch (row)
    {
    case RowH: m_h = _min(at, 0.9999f); break;
    case RowS: m_s = at; break;
    case RowV: m_v = at; break;
    default: SetRgb(With(row, at)); break;
    }
}

void CUIColorPicker::SetRgb(u32 color)
{
    const float r = color_get_R(color) / 255.f, g = color_get_G(color) / 255.f, b = color_get_B(color) / 255.f;
    const float mx = std::max({ r, g, b }), mn = std::min({ r, g, b }), d = mx - mn;
    m_v = mx;
    m_s = mx > 0.f ? d / mx : 0.f;
    // a grey keeps the hue it had
    if (d > 0.f)
    {
        const float h = mx == r ? (g - b) / d : (mx == g ? 2.f + (b - r) / d : 4.f + (r - g) / d);
        m_h = h / 6.f - std::floor(h / 6.f);
    }
}

void CUIColorPicker::SetColor(u32 color)
{
    SetRgb(color);
    m_wrong = nullptr;
    Refresh();
}

void CUIColorPicker::SetOldColor(u32 color)
{
    m_old_color = color | 0xFF000000;
    Refresh();
}

void CUIColorPicker::Changed()
{
    m_wrong = nullptr;
    Refresh();
    if (onChange)
        onChange(Color());
}

void CUIColorPicker::Refresh()
{
    string64 text;
    // a field the player is typing into keeps what he types, and so does one that did not read
    const auto show = [&](CUIEditBox* field) {
        if (field && field != m_wrong && !field->IsInputFocused())
            field->SetText(text);
    };
    for (u8 i = 0; i < RowCount; ++i)
    {
        const float at = At(i);
        if (m_scales[i])
        {
            m_scales[i]->Put(at);
            m_scales[i]->Stale();
        }
        xr_sprintf(text, "%d", iFloor(at * color_rows[i].most + 0.5f));
        show(m_fields[i]);
    }
    if (m_wheel)
        m_wheel->Put(m_h, m_s);
    const auto hex = [&](u32 color) { xr_sprintf(text, "%02X%02X%02X", color_get_R(color), color_get_G(color), color_get_B(color)); };
    hex(Color());
    show(m_hexSrgb);
    hex(each_of(Color(), to_linear));
    show(m_hexLinear);

    if (m_old)
        m_old->style.Edit().fill = m_old_color;
    if (m_new)
        m_new->style.Edit().fill = Color();
    Stale();
}

bool CUIColorPicker::Commit(const CUIEditBox* field)
{
    pcstr text = field->GetText();
    char* end = nullptr;
    for (u8 i = 0; i < RowCount; ++i)
    {
        if (field != m_fields[i])
            continue;
        const float value = float(strtod(text, &end));
        if (end == text || *end)
            return false;
        Set(i, std::clamp(value / color_rows[i].most, 0.f, 1.f));
        return true;
    }

    // six digits, a pasted '#' before them; eight are with the alpha, which the colour has not
    if (*text == '#')
        ++text;
    const size_t length = xr_strlen(text);
    const u32 value = u32(strtoul(text, &end, 16));
    if ((length != 6 && length != 8) || *end)
        return false;
    const u32 rgb = 0xFF000000 | (length == 8 ? value >> 8 : value);
    SetRgb(field == m_hexLinear ? each_of(rgb, to_srgb) : rgb);
    return true;
}

void CUIColorPicker::FinishInput(bool keep)
{
    for (CUIColorScale* scale : m_scales)
    {
        if (scale)
            scale->Release();
    }
    if (m_wheel)
        m_wheel->Release();
    const auto finish = [&](CUIEditBox* field) {
        if (!field || !field->IsInputFocused())
            return;
        field->CaptureFocus(false);
        SetKeyboardCapture(field, false);
        if (keep && Commit(field))
            Changed();
    };
    for (CUIEditBox* field : m_fields)
        finish(field);
    finish(m_hexSrgb);
    finish(m_hexLinear);
    m_wrong = nullptr;
    Refresh();
}

void CUIColorPicker::SendMessage(CUIWindow* pWnd, s16 msg, void* pData)
{
    CUIWindow::SendMessage(pWnd, msg, pData);
    if (msg == EDIT_TEXT_CANCEL)
    {
        m_wrong = nullptr;
        Refresh();
    }
    else if (msg == EDIT_TEXT_COMMIT)
    {
        const auto* field = smart_cast<const CUIEditBox*>(pWnd);
        if (!field)
            return;
        if (Commit(field))
            Changed();
        else
        {
            m_wrong = field;
            Stale();
        }
    }
}

void CUIColorPicker::Draw()
{
    CUIWindow::Draw();
    if (!m_wrong)
        return;
    SUIShapeStyle outline;
    UITheme::Color("bad", outline.line);
    outline.border = g_picker_look->wrong;
    Frect rect;
    m_wrong->GetAbsoluteRect(rect);
    UIShape::Draw(rect, outline);
}
