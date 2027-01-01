// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Talk/UISleepStatic.h"

#include "xrCore/Tuning.h"
#include "xrInterface/Model/Talk.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/ui_base.h"

namespace
{
struct SleepPictureData
{
    float width, height, hour_width, hours_shown;
    void Read(const Tuning::Section& in)
    {
        in(width, "width");
        in(height, "height");
        in(hour_width, "hour_width");
        in(hours_shown, "hours_shown");
    }
};
const Tuning::Table<SleepPictureData> g_sleep_picture{"engine_sleep_picture"};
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

    const SleepPictureData& picture = *g_sleep_picture;
    const float from = float(hour) * picture.hour_width;
    const float to = from + picture.hours_shown * picture.hour_width;
    const float end = _min(to, picture.width);
    m_rest = to - end;

    const auto place = [&picture](CUIStaticItem& item, const float left, const float right)
    {
        item.SetTextureRect({{left, 0.f}, {right, picture.height}});
        item.SetSize({float(iFloor((right - left) * UI().get_current_kx())), picture.height});
    };
    place(m_UIStaticItem, from, end);
    place(m_UIStaticItem2, 0.f, m_rest);
}

void CUISleepStatic::InitTextureEx(LPCSTR tex_name, LPCSTR sh_name)
{
    inherited::InitTextureEx(tex_name, sh_name);
    CUITextureMaster::InitTexture(tex_name, &m_UIStaticItem2, GEnv.UIRender->UpdateShaderName(tex_name, sh_name));
}
