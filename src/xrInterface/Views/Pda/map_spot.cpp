// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Pda/map_spot.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// configs\engine\map_marks.ltx
struct MapSpots
{
    u32 faint_alpha, hint_wait;
    float timer_least;

    void Read(const Tuning::Section& in)
    {
        in(faint_alpha, "faint_alpha", 0, 255);
        in(hint_wait, "hint_wait");
        in(timer_least, "timer_least");
    }
};
const Tuning::Table<MapSpots> g_map_spots{"engine_map_spots"};
} // namespace

// ---- a spot ----------------------------------------------------------------------------------------------------------

void CMapSpot::Load(CUIXml& xml, const pcstr path)
{
    CUIXmlInitBase::InitStatic(xml, path, 0, this);
    if (!Heading())
    {
        SetWidth(GetWidth() * UI().get_current_kx());
        SetStretchTexture(true);
    }

    m_scales = xml.ReadAttribInt(path, 0, "scale", 0) == 1;
    m_scale_bounds.x = xml.ReadAttribFlt(path, 0, "scale_min", -1.f);
    if (m_scales)
    {
        m_scale_bounds.y = xml.ReadAttribFlt(path, 0, "scale_max", -1.f);
        R_ASSERT2(m_scale_bounds.x > 0 && m_scale_bounds.y > 0, path);
    }
    m_layer = xml.ReadAttribInt(path, 0, "location_level", 0);

    m_origin_size = GetWndSize();
    m_own_color = m_color = GetTextureColor();
    m_follows_heading = Heading() && !GetConstHeading();

    string512 brackets;
    strconcat(brackets, path, ":static_border");
    if (!xml.NavigateToNode(brackets))
        return;
    m_brackets = UIHelper::CreateStatic(xml, brackets, this);
    m_brackets->Show(false);
    if (!Heading())
    {
        m_brackets->SetWidth(m_brackets->GetWidth() * UI().get_current_kx());
        m_brackets->SetStretchTexture(true);
    }
}

void CMapSpot::Assign(const ui::MarkView& mark, const MapSpotRole role)
{
    m_mark = mark.id;
    m_role = role;
    m_color = m_own_color;
    SetTextureColor(m_color);
    if (m_brackets)
        m_brackets->Show(false);
    ResetColorAnimation();
    ResetXformAnimation(mark.appeared);
}

void CMapSpot::Tell(const ui::MarkView& mark, const float turn)
{
    m_of_task = mark.of_task;
    SetMotion({}, mark.faint ? color_rgba(255, 255, 255, g_map_spots->faint_alpha) : 0xffffffff);
    if (m_role != MapSpotRole::Spot)
        return;
    if (m_brackets)
        m_brackets->Show(mark.followed);
    if (m_follows_heading)
        SetHeading(turn + mark.heading);
    if (const u32 color = mark.color.value_or(m_own_color); m_color != color)
    {
        m_color = color;
        SetTextureColor(color);
    }
}

void CMapSpot::SetPointerAlpha(const u32 alpha)
{
    if (const u32 color = subst_alpha(m_own_color, alpha); m_color != color)
    {
        m_color = color;
        SetTextureColor(color);
    }
}

void CMapSpot::Scale(const float zoom)
{
    if (m_scales)
        SetWndSize(Fvector2(m_origin_size).mul(clampr(zoom, m_scale_bounds.x, m_scale_bounds.y)));
}

void CMapSpot::Update()
{
    if (IsColorAnimationPresent())
        SetTextureColor(m_color);
    inherited::Update();
    if (m_bCursorOverWindow && Device.dwTimeContinual > m_dwFocusReceiveTime + g_map_spots->hint_wait)
        GetMessageTarget()->SendMessage(this, MAP_SHOW_HINT, nullptr);
}

bool CMapSpot::OnMouseDown(const int mouse_btn)
{
    if (mouse_btn == MOUSE_1 && m_of_task)
        GetMessageTarget()->SendMessage(this, MAP_SELECT_SPOT);
    // The buttons of a gamepad that click otherwise are the page's.
    else if (mouse_btn == MOUSE_2 || (mouse_btn == MOUSE_1 && pInput->IsCurrentInputTypeController()))
        GetMessageTarget()->SendMessage(this, MAP_SELECT_SPOT2);
    else
        return false;
    return true;
}

void CMapSpot::OnFocusLost()
{
    inherited::OnFocusLost();
    GetMessageTarget()->SendMessage(this, MAP_HIDE_HINT, nullptr);
}

// ---- a spot of the small map -----------------------------------------------------------------------------------------

void CMiniMapSpot::Load(CUIXml& xml, const pcstr path)
{
    inherited::Load(xml, path);

    const Frect shown = m_UIStaticItem.GetTextureRect();
    m_above = LoadIcon(xml, path, "texture_above");
    m_below = LoadIcon(xml, path, "texture_below");
    m_normal = LoadIcon(xml, path, "texture");
    const bool of_storeys = m_above.shader->inited() && m_below.shader->inited();
    m_UIStaticItem.SetTextureRect(of_storeys ? m_normal.rect : shown);
}

CMiniMapSpot::Icon CMiniMapSpot::LoadIcon(CUIXml& xml, const pcstr path, const pcstr name)
{
    string256 node;
    strconcat(node, path, ":", name);
    if (!xml.NavigateToNode(node, 0))
        return {};

    const pcstr texture = xml.Read(node, 0, nullptr);
    CUITextureMaster::InitTexture(texture, &m_UIStaticItem);
    Icon icon{m_UIStaticItem.GetShader(), m_UIStaticItem.GetTextureRect()};
    // A file and not a piece of one: the layout says what part of it is the picture.
    if (strchr(texture, _DELIMITER))
    {
        const float x = xml.ReadAttribFlt(node, 0, "x", 0.f);
        const float y = xml.ReadAttribFlt(node, 0, "y", 0.f);
        const float width = xml.ReadAttribFlt(node, 0, "width", xml.ReadAttribFlt(path, 0, "width", 0.f));
        const float height = xml.ReadAttribFlt(node, 0, "height", xml.ReadAttribFlt(path, 0, "height", 0.f));
        icon.rect.set(x, y, x + width, y + height);
    }
    return icon;
}

void CMiniMapSpot::Tell(const ui::MarkView& mark, const float turn)
{
    inherited::Tell(mark, turn);
    if (m_storey == mark.storey || !m_above.shader->inited() || !m_below.shader->inited())
        return;
    m_storey = mark.storey;
    const Icon& icon = m_storey > 0 ? m_above : m_storey < 0 ? m_below : m_normal;
    m_UIStaticItem.SetShader(icon.shader);
    m_UIStaticItem.SetTextureRect(icon.rect);
}

// ---- a spot with icons and a timer -----------------------------------------------------------------------------------

void CComplexMapSpot::Load(CUIXml& xml, const pcstr path)
{
    inherited::Load(xml, path);

    const XML_NODE stored_root = xml.GetLocalRoot();
    xml.SetLocalRoot(xml.NavigateToNode(path, 0));
    constexpr pcstr names[] = {"left_icon", "right_icon", "top_icon", "timer"};
    for (size_t i = 0; i < m_parts.size(); ++i)
    {
        auto* const window = xr_new<CUIStatic>(names[i]);
        AttachChild(window);
        window->SetAutoDelete(true);
        CUIXmlInitBase::InitStatic(xml, names[i], 0, window);
        m_parts[i] = {window, window->GetWndRect()};
    }
    m_parts.back().window->Show(false);
    xml.SetLocalRoot(stored_root);
}

void CComplexMapSpot::Tell(const ui::MarkView& mark, const float turn)
{
    inherited::Tell(mark, turn);
    CUIStatic& timer = *m_parts.back().window;
    timer.Show(mark.timer.size() && timer.GetWndSize().x > g_map_spots->timer_least);
    timer.SetText(mark.timer.c_str());
}

void CComplexMapSpot::SetWndSize(const Fvector2& size)
{
    inherited::SetWndSize(size);
    if (m_origin_size.x == 0.f || m_origin_size.y == 0.f)
        return;

    const float k = size.x / m_origin_size.x;
    for (const Part& part : m_parts)
    {
        if (!part.window)
            continue;
        Frect rect;
        rect.mul(part.origin, k, k);
        // The timer stands over the middle.
        if (&part == &m_parts.back())
            rect.add(0.5f * (size.x - rect.width()) - rect.lt.x, 0.f);
        part.window->SetWndRect(rect);
    }
}
