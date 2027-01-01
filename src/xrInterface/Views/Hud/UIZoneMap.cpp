// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Hud/UIZoneMap.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Pda/UIMap.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct ZoneMapLook
{
    float across, told_from;
    void Read(const Tuning::Section& in)
    {
        in(across, "across", 1.f);
        in(told_from, "told_from");
    }
};
const Tuning::Table<ZoneMapLook> g_zone_map_look{"engine_hud_look_map"};
} // namespace

CUIZoneMap::CUIZoneMap(bool round) : CUIWindow("CUIZoneMap")
{
    SetAutoDelete(true);
    StayAwake(true);

    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "zone_map.xml");
    m_frame = UIHelper::CreateStatic(xml, "minimap:level_frame", this);
    m_background = UIHelper::CreateStatic(xml, "minimap:background", this);

    m_map = xr_new<CUIMiniMap>();
    m_map->SetAutoDelete(true);
    m_map->EnableHeading(true);
    m_map->SetRounded(round);
    m_map->SetRim(xml.ReadAttribFlt("minimap:level_frame", 0, "rim", 0.f));
    m_opacity = xml.ReadAttribFlt("minimap:level_frame", 0, "opacity", 0.f);
    m_frame->AttachChild(m_map);
    m_map->Show(false);
    CUIStatic* const player = UIHelper::CreateStatic(xml, "minimap:center", m_frame);

    m_clock = UIHelper::CreateStatic(xml, "minimap:clock_wnd", m_background, false);
    m_distance = UIHelper::CreateStatic(xml, "minimap:background:dist_text", m_background, false);
    m_compass = UIHelper::CreateStatic(xml, "minimap:compass", m_background);
    m_letter_radius = xml.ReadAttribFlt("minimap:compass", 0, "radius", 0.f);
    CUIStatic* const counter = UIHelper::CreateStatic(xml, "minimap:static_counter", m_background);
    m_people = UIHelper::CreateStatic(xml, "minimap:static_counter:text_static", counter);

    if (round)
    {
        const float kx = UICore::get_current_kx();
        const float high = m_frame->GetHeight() * UI_BASE_HEIGHT * kx;
        m_frame->SetWndSize({high / kx, high});
        m_frame->SetWndPos(Fvector2{m_frame->GetWndPos()}.mul(UI_BASE_HEIGHT));

        const float background = m_background->GetHeight() * UI_BASE_HEIGHT;
        m_background->SetWndSize({background * kx, background});
        Fvector2 centre;
        m_frame->GetWndRect().getcenter(centre);
        m_background->SetWndPos(centre);

        for (CUIStatic* const piece : {m_compass, m_clock, counter})
            if (piece)
                piece->SetWndPos(Fvector2{piece->GetWndPos()}.mul(m_background->GetWndSize()));
    }
    player->SetWndPos(Fvector2{m_frame->GetWndSize()}.mul(0.5f));

    Frect whole = m_frame->GetWndRect();
    whole.lt.min(m_background->GetWndRect().lt);
    whole.rb.max(m_background->GetWndRect().rb);
    SetWndRect(whole);
    m_frame->MoveWndDelta(-whole.lt.x, -whole.lt.y);
    m_background->MoveWndDelta(-whole.lt.x, -whole.lt.y);

    ui::Hud& hud = ui::hud();
    m_binder.Bind(hud.place, this, &CUIZoneMap::ShowPlace);
    m_binder.Bind(hud.clock, [this](const shared_str& clock)
    {
        if (m_clock)
            m_clock->SetText(clock.c_str());
    });
    m_binder.Bind(hud.contacts, [this](u32 people)
    {
        string16 text{};
        if (people)
            xr_sprintf(text, "%u", people);
        m_people->SetText(text);
    });
}

void CUIZoneMap::ShowPlace(const ui::HudMap& place)
{
    m_map->Show(place.level.size() != 0);
    if (!m_map->IsShown())
        return;
    m_map->Initialize(place.level, "hud" DELIMITER "default");
    const float zoom = m_frame->GetWidth() / g_zone_map_look->across * place.zoom;
    m_map->SetWndSize({m_map->BoundRect().width() * zoom, m_map->BoundRect().height() * zoom});
    if (place.storey >= 0)
    {
        string_path sheet;
        xr_sprintf(sheet, "%s#%d", m_map->m_texture.c_str(), place.storey);
        m_map->InitTextureEx(sheet, m_map->m_shader_name.c_str());
    }
    if (m_opacity > 0.f)
        m_map->SetTextureColor(color_rgba(255, 255, 255, u32(iFloor(m_opacity * 255.f))));
}

void CUIZoneMap::Turn(float heading)
{
    m_map->SetHeading(heading);
    if (m_letter_radius > 0.f)
        m_compass->SetMotion({-_sin(heading) * m_letter_radius * UICore::get_current_kx(), -_cos(heading) * m_letter_radius});
    else
        m_compass->SetHeading(heading);
}

void CUIZoneMap::AnimateContacts() { m_people->ResetColorAnimation(); }

void CUIZoneMap::Update()
{
    m_binder.Show(ui::hud());

    float heading, pitch;
    Device.vCameraDirection.getHP(heading, pitch);
    Turn(-heading);
    if (m_map->IsShown())
    {
        m_frame->GetAbsoluteRect(m_map->WorkingArea());
        m_map->SetActivePoint(Device.vCameraPosition);
    }
    CUIWindow::Update();

    if (!m_distance || std::exchange(m_told_distance, m_map->GetPointerDistance()) == m_map->GetPointerDistance())
        return;
    string64 text{};
    if (m_told_distance > g_zone_map_look->told_from)
        xr_sprintf(text, "%.0f m", m_told_distance);
    m_distance->SetText(text);
}
