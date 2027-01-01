#include "pch.hpp"
#include "UIProgressShape.h"
#include "UIQuads.h"
#include "Include/xrRender/UIShader.h"
#include "Include/xrRender/UIRender.h"
#include "ControlDefaults.h"

namespace
{
struct RoundGauge
{
    float softness;

    void Read(const Tuning::Section& in) { in(softness, "softness"); }
};
const Tuning::Table<RoundGauge> g_round_gauge{"engine_round_gauge"};
} // namespace

CUIProgressShape::CUIProgressShape() : CUIStatic("CUIProgressShape"), m_sectorCount(ui::g_control_defaults->circle_sectors) {}

void CUIProgressShape::SetPos(float pos) { Change(m_stage, pos); }

void CUIProgressShape::SetTextVisible(bool b) { Change(m_bText, b); }

void make_rot_tex(Fvector2& pt, float src, float sin_a, float cos_a)
{
    pt.x = src * sin_a;
    pt.y = src * cos_a;
}

float calc_color(u32 idx, u32 total, float stage, float max_stage, bool blend)
{
    float kk = (stage / max_stage) * (float(total + 1));
    if (blend)
    {
        return (1 / (exp((float(idx) - kk) * g_round_gauge->softness) + 1.0f));
    }

    if ((float)idx < kk)
    {
        return 1.0f;
    }
    return 0.0f;
}

void CUIProgressShape::Draw()
{
    if (m_pBackground)
        m_pBackground->Paint();

    CUIStatic* origin = m_pTexture ? m_pTexture : this;

    if (m_bText)
    {
        origin->DrawText();
    }

    Fvector2 tsize{};
    origin->GetShader()->GetBaseTextureResolution(tsize);

    Frect pos_rect;
    origin->GetAbsoluteRect(pos_rect);
    UI().ClientToScreenScaled(pos_rect.lt, pos_rect.lt.x, pos_rect.lt.y);
    UI().ClientToScreenScaled(pos_rect.rb, pos_rect.rb.x, pos_rect.rb.y);

    Fvector2 center_pos;
    pos_rect.getcenter(center_pos);

    Frect tex_rect = origin->GetUIStaticItem().GetTextureRect();

    tex_rect.lt.x /= tsize.x;
    tex_rect.lt.y /= tsize.y;
    tex_rect.rb.x /= tsize.x;
    tex_rect.rb.y /= tsize.y;

    Fvector2 center_tex;
    tex_rect.getcenter(center_tex);

    float radius_pos = pos_rect.width() / 2.0f;

    float radius_tex = tex_rect.width() / 2.0f;

    float curr_angle = m_angle_begin;
    float sin_a = _sin(curr_angle);
    float cos_a = _cos(curr_angle);
    Fvector2 start_pos_pt, prev_pos_pt;
    Fvector2 start_tex_pt, prev_tex_pt;

    start_pos_pt.set(0.0f, -radius_pos);
    prev_pos_pt = start_pos_pt;

    start_tex_pt.set(0.0f, -radius_tex);
    prev_tex_pt = start_tex_pt;

    make_rot_tex(prev_pos_pt, start_pos_pt.y, sin_a, cos_a);
    make_rot_tex(prev_tex_pt, start_tex_pt.y, sin_a, cos_a);

    float angle_range = PI_MUL_2;
    if (m_bClockwise)
    {
        angle_range = -abs(m_angle_end - m_angle_begin);
    }
    else
    {
        angle_range = abs(m_angle_end - m_angle_begin);
    }

    UIQuads quads;
    for (u32 i = 0; i < m_sectorCount; ++i)
    {
        float ffff = calc_color(i + 1, m_sectorCount, m_stage, 1.0f, m_blend);
        u32 color = color_argb_f(ffff, 1.0f, 1.0f, 1.0f);

        Fvector2 tp;
        tp.set(prev_pos_pt);
        tp.add(center_pos);

        Fvector2 tx;
        tx.set(prev_tex_pt);
        tx.add(center_tex);

        Fvector2 tp1;
        Fvector2 tx1;
        tp1.set(tp);
        tx1.set(tx);

        curr_angle += angle_range / float(m_sectorCount);

        sin_a = _sin(curr_angle);
        cos_a = _cos(curr_angle);

        make_rot_tex(prev_pos_pt, start_pos_pt.y, sin_a, cos_a);
        make_rot_tex(prev_tex_pt, start_tex_pt.y, sin_a, cos_a);

        tp.set(prev_pos_pt);
        tp.add(center_pos);

        tx.set(prev_tex_pt);
        tx.add(center_tex);

        const UIVertex centre{center_pos.x, center_pos.y, 0, color, center_tex.x, center_tex.y};
        const UIVertex from{tp1.x, tp1.y, 0, color, tx1.x, tx1.y}, to{tp.x, tp.y, 0, color, tx.x, tx.y};
        if (m_bClockwise)
            quads.Triangle(centre, from, to);
        else
            quads.Triangle(centre, to, from);
    }

    quads.Draw(origin->GetShader(), UI().m_currentPointType);
}
