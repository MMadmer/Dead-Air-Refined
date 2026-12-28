// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Menu/UIColorPicker.h"

#include "xrEngine/xr_input.h"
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
    case WINDOW_MOUSE_WHEEL_UP: Move(m_at - step); return true;
    case WINDOW_MOUSE_WHEEL_DOWN: Move(m_at + step); return true;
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
        std::abs(state.x) > 0.5f && std::abs(state.y) < 0.2f)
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
    constexpr float every = 4.25f, wide = 2.15f;
    const int ticks = _max(2, iFloor(rect.width() / (every * kx)));
    const float room = rect.width() / float(ticks);
    for (int i = 0; i < ticks && colour; ++i)
    {
        SUIShapeStyle tick;
        tick.fill = colour(float(i) / float(ticks - 1));
        tick.grain = 0.f;
        const float from = rect.lt.x + room * float(i);
        UIShape::Draw(Frect().set(from, rect.lt.y + 3.f, from + wide * kx, rect.rb.y - 3.f), tick);
    }
    if (const SUIShapeSkin* skin = UITheme::Skin("slider_runner"))
    {
        const float half = rect.height() * 0.25f * kx;
        const float x = rect.lt.x + half + m_at * (rect.width() - half * 2.f);
        UIShape::Draw(Frect().set(x - half, rect.lt.y, x + half, rect.rb.y),
            skin->looks[m_bCursorOverWindow ? SUIShapeSkin::Highlight : SUIShapeSkin::Normal]);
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
    for (u8 i = 0; i < RowCount; ++i)
    {
        string256 row;
        strconcat(row, path, ":", color_rows[i].node);
        UIHelper::CreateStatic(xml, strconcat(node, row, ":caption"), this, false);
        CUIColorScale* scale = m_scales[i] = xr_new<CUIColorScale>();
        scale->SetAutoDelete(true);
        AttachChild(scale);
        CUIXmlInit::InitWindow(xml, strconcat(node, row, ":track"), 0, scale);
        scale->step = 1.f / color_rows[i].most * (i < RowR ? 1.f : 3.f);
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
    case RowH: return hsv_of(_min(at, 0.9999f), _max(m_s, 0.55f), _max(m_v, 0.6f));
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
    outline.border = 1.4f;
    Frect rect;
    m_wrong->GetAbsoluteRect(rect);
    UIShape::Draw(rect, outline);
}
