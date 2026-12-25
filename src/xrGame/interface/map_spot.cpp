#include "StdAfx.h"
#include "interface/map_spot.h"
#include "level/map_manager.h"

#include "xrUICore/XML/UIXmlInitBase.h"
#include "object/Level.h"
#include "xrEngine/xr_object.h"
#include "Common/object_broker.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "interface/ui/UIHelper.h"

#include "Include/xrRender/UIShader.h"
#include "level/GametaskManager.h"
#include "level/GameTask.h"
#include "base/date_text.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/Static/UILanimController.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/UIMessages.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/xrUIXmlParser.h"

CMapSpot::CMapSpot() : CUIStatic("Map Spot") {}

void CMapSpot::Load(CUIXml& xml, LPCSTR path)
{
    CUIXmlInitBase::InitStatic(xml, path, 0, this);
    if (!Heading())
    {
        SetWidth(GetWidth() * UI().get_current_kx());
        SetStretchTexture(true);
    }

    int i = xml.ReadAttribInt(path, 0, "scale", 0);
    m_bScale = (i == 1);
    m_scale_bounds.x = xml.ReadAttribFlt(path, 0, "scale_min", -1.0f);
    if (m_bScale)
    {
        m_scale_bounds.y = xml.ReadAttribFlt(path, 0, "scale_max", -1.0f);
        R_ASSERT2((m_scale_bounds.x > 0 && m_scale_bounds.y > 0), path);
    }
    m_location_level = xml.ReadAttribInt(path, 0, "location_level", 0);

    m_originSize = GetWndSize();
    m_own_color = GetTextureColor();
    m_follows_heading = Heading() && !GetConstHeading();

    string512 str;
    strconcat(sizeof(str), str, path, ":static_border");
    if (xml.NavigateToNode(str))
    {
        m_border_static = UIHelper::CreateStatic(xml, str, this);
        m_border_static->Show(false);
        if (!Heading())
        {
            m_border_static->SetWidth(m_border_static->GetWidth() * UI().get_current_kx());
            m_border_static->SetStretchTexture(true);
        }
    }
}

void CMapSpot::Assign(const CMapLocation& location, const MapSpotRole role)
{
    m_location = location.Id();
    m_role = role;
    show_static_border(false);
    ResetColorAnimation();
    ResetXformAnimation(location.Appeared());
}

CMapLocation* CMapSpot::MapLocation() const { return Level().MapManager().Find(m_location); }

void CMapSpot::Update()
{
    inherited::Update();
    if (m_bCursorOverWindow)
    {
        if (Device.dwTimeContinual > m_dwFocusReceiveTime + 500)
        {
            GetMessageTarget()->SendMessage(this, MAP_SHOW_HINT, nullptr);
        }
    }
}

bool CMapSpot::OnMouseDown(int mouse_btn)
{
    switch (mouse_btn)
    {
    case MOUSE_1:
    {
        CGameTask* t = Level().GameTaskManager().HasGameTask(m_location, true);
        if (t)
        {
            GetMessageTarget()->SendMessage(this, MAP_SELECT_SPOT);
            return true;
        }
        return false;
    }
    case MOUSE_2:
    {
        GetMessageTarget()->SendMessage(this, MAP_SELECT_SPOT2);
        return true;
    }
    default:
        return false;
    }
}

void CMapSpot::OnFocusLost()
{
    inherited::OnFocusLost();
    GetMessageTarget()->SendMessage(this, MAP_HIDE_HINT, nullptr);
}

void CMapSpot::show_static_border(bool status)
{
    if (m_border_static)
    {
        m_border_static->Show(status);
    }
}

// -------------------------------------------------------------------------------------------------

void CMiniMapSpot::Load(CUIXml& xml, LPCSTR path)
{
    inherited::Load(xml, path);

    const Frect texture_rect = m_UIStaticItem.GetTextureRect();
    LoadIcon(xml, path, "texture_above", m_icon_above, m_tex_rect_above);
    LoadIcon(xml, path, "texture_below", m_icon_below, m_tex_rect_below);
    LoadIcon(xml, path, "texture", m_icon_normal, m_tex_rect_normal);
    m_UIStaticItem.SetTextureRect(texture_rect);
}

void CMiniMapSpot::LoadIcon(CUIXml& xml, LPCSTR path, LPCSTR name, ui_shader& icon, Frect& rect)
{
    string256 node;
    strconcat(node, path, ":", name);
    if (!xml.NavigateToNode(node, 0))
        return;

    LPCSTR texture = xml.Read(node, 0, nullptr);
    CUITextureMaster::InitTexture(texture, &m_UIStaticItem);
    icon = m_UIStaticItem.GetShader();

    if (strchr(texture, _DELIMITER))
    {
        const float x = xml.ReadAttribFlt(node, 0, "x", 0.f);
        const float y = xml.ReadAttribFlt(node, 0, "y", 0.f);
        const float width = xml.ReadAttribFlt(node, 0, "width", xml.ReadAttribFlt(path, 0, "width", 0.f));
        const float height = xml.ReadAttribFlt(node, 0, "height", xml.ReadAttribFlt(path, 0, "height", 0.f));
        rect.set(x, y, x + width, y + height);
    }
    else
        rect = m_UIStaticItem.GetTextureRect();
}

void CMiniMapSpot::SetHeight(const float height)
{
    constexpr float storey = 1.8f;
    if (!m_icon_above->inited() || !m_icon_below->inited())
        return;

    const bool above = height > storey, below = height < -storey;
    m_UIStaticItem.SetShader(above ? m_icon_above : below ? m_icon_below : m_icon_normal);
    m_UIStaticItem.SetTextureRect(above ? m_tex_rect_above : below ? m_tex_rect_below : m_tex_rect_normal);
}

/// ---------------------------------------------------------------------------------------------
void CUIStaticOrig::InitWndOrigin()
{
    m_origin_pos = GetWndPos();
    m_origin_size = GetWndSize();
}

void CUIStaticOrig::ScaleOrigin(float k)
{
    SetWndPos(Fvector2().set(m_origin_pos.x * k, m_origin_pos.y * k));
    SetWndSize(Fvector2().set(m_origin_size.x * k, m_origin_size.y * k));
}

static constexpr u32 TimerPeriod = 310; // milliseconds

CUIStaticOrig* CComplexMapSpot::CreateStaticOrig(CUIXml& xml, LPCSTR ui_path)
{
    CUIStaticOrig* ui = xr_new<CUIStaticOrig>();
    AttachChild(ui);
    ui->SetAutoDelete(true);
    CUIXmlInitBase::InitStatic(xml, ui_path, 0, ui);
    ui->InitWndOrigin();
    return ui;
}

void CComplexMapSpot::Load(CUIXml& xml, LPCSTR path) // complex_spot_template
{
    inherited::Load(xml, path);

    XML_NODE stored_root = xml.GetLocalRoot();
    XML_NODE node = xml.NavigateToNode(path, 0);
    xml.SetLocalRoot(node);

    CreateStaticOrig(xml, "left_icon");
    CreateStaticOrig(xml, "right_icon");
    CreateStaticOrig(xml, "top_icon");
    m_timer = CreateStaticOrig(xml, "timer");

    xml.SetLocalRoot(stored_root);
}

void CComplexMapSpot::SetTimerFinish(const ALife::_TIME_ID time)
{
    if (m_timer_finish == time)
        return;
    m_timer_finish = time;
    m_timer_age = TimerPeriod;
}

void CComplexMapSpot::Update()
{
    inherited::Update();

    const ALife::_TIME_ID now = Level().GetGameTime();
    const bool counting = now < m_timer_finish && m_timer->GetWndSize().x > 5.0f;
    m_timer->Show(counting);
    if (!counting)
        return;

    m_timer_age += Device.dwTimeDelta;
    if (m_timer_age >= TimerPeriod)
    {
        m_timer_age = 0;
        m_timer->TextItemControl()->SetText(
            GetTimeAsString(m_timer_finish - now, InventoryUtilities::etpTimeToMinutes, ':', false).c_str());
    }
}

void CComplexMapSpot::SetWndSize(const Fvector2& size)
{
    inherited::SetWndSize(size);

    if (m_originSize.x == 0.0f || m_originSize.y == 0.0f)
    {
        return;
    }
    float k = size.x / m_originSize.x;

    for (auto it = m_ChildWndList.begin(); m_ChildWndList.end() != it; ++it)
    {
        CUIStaticOrig* static_orig = smart_cast<CUIStaticOrig*>(*it);
        if (static_orig)
        {
            static_orig->ScaleOrigin(k);
        }
    }

    if (m_timer)
    {
        float xp = 0.5f * (GetWndSize().x - m_timer->GetWndSize().x);
        m_timer->SetWndPos(Fvector2().set(xp, m_timer->GetWndPos().y));
    }
}
