// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Talk/UISleepStatic.h"

#include "xrInterface/Model/Talk.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/ui_base.h"

namespace
{
constexpr float sleep_picture_width = 2048.f, sleep_picture_height = 128.f;
constexpr float sleep_hour_width = 85.f, sleep_hours_shown = 7.f;
} // namespace

CUISleepStatic::CUISleepStatic() : CUIStatic("CUISleepStatic") { StayAwake(true); }

void CUISleepStatic::Draw()
{
    Frect rect;
    GetAbsoluteRect(rect);
    m_UIStaticItem.SetPos(rect.lt.x, rect.lt.y);
    m_UIStaticItem.Render();
    if (m_rest <= 0.f)
        return;
    m_UIStaticItem2.SetPos(rect.lt.x + m_UIStaticItem.GetSize().x, rect.lt.y);
    m_UIStaticItem2.Render();
}

void CUISleepStatic::Update()
{
    ui::Sleep& sleep = ui::sleep();
    sleep.Refresh();
    const u32 hour = (sleep.minute / 60 + u32(_max(sleep.hours - 1, 0))) % 24;
    if (m_hour == hour)
        return;
    m_hour = hour;
    Stale();

    const float from = float(hour) * sleep_hour_width;
    const float to = from + sleep_hours_shown * sleep_hour_width;
    const float end = _min(to, sleep_picture_width);
    m_rest = to - end;

    const auto place = [](CUIStaticItem& item, const float left, const float right)
    {
        item.SetTextureRect({{left, 0.f}, {right, sleep_picture_height}});
        item.SetSize({float(iFloor((right - left) * UI().get_current_kx())), sleep_picture_height});
    };
    place(m_UIStaticItem, from, end);
    place(m_UIStaticItem2, 0.f, m_rest);
}

void CUISleepStatic::InitTextureEx(LPCSTR tex_name, LPCSTR sh_name)
{
    inherited::InitTextureEx(tex_name, sh_name);
    CUITextureMaster::InitTexture(tex_name, &m_UIStaticItem2, GEnv.UIRender->UpdateShaderName(tex_name, sh_name));
}
