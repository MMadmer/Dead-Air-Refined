#include "StdAfx.h"
#include "level/Tracer.h"
#include "xrEngine/Render.h"

#include "Include/xrRender/UIShader.h"
#include "xrUICore/UIQuads.h"
#include "xrCore/_fbox2.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\bullet_traces.ltx
struct Tracers
{
    shared_str shader, texture;
    float flash_size, flash_speed;
    Fvector2 sheet, flash_from, flash_to, streak_from, streak_to; // pixels

    void Read(const Tuning::Section& in)
    {
        in(shader, "shader");
        in(texture, "texture");
        in(flash_size, "flash_size");
        in(flash_speed, "flash_speed", 1.f);
        in(sheet, "sheet");
        in(flash_from, "flash_from");
        in(flash_to, "flash_to");
        in(streak_from, "streak_from");
        in(streak_to, "streak_to");
    }

    Fbox2 on_sheet(const Fvector2& from, const Fvector2& to) const
    {
        Fbox2 place;
        place.min.set(from.x / sheet.x, from.y / sheet.y);
        place.max.set(to.x / sheet.x, to.y / sheet.y);
        return place;
    }
};
const Tuning::Table<Tracers> g_tracers{"engine_tracers"};
} // namespace

CTracer::CTracer()
{
    cpcstr sh_name = READ_IF_EXISTS(pSettings, r_string, "bullet_manager", "tracer_shader", g_tracers->shader.c_str());
    cpcstr tx_name = READ_IF_EXISTS(pSettings, r_string, "bullet_manager", "tracer_texture", g_tracers->texture.c_str());
    m_circle_size_k = pSettings->read_if_exists<float>("bullet_manager", "fire_circle_k", g_tracers->flash_size);

    sh_Tracer->create(sh_name, tx_name);

    m_aColors.clear();
    string64 LineName;

    m_aColors.reserve(255);
    for (u8 i = 0; i < 255; i++)
    {
        xr_sprintf(LineName, "color_%d", i);
        if (!pSettings->line_exist("tracers_color_table", LineName))
            break;
        u32 clr = pSettings->r_color("tracers_color_table", LineName);

        m_aColors.push_back(clr);
    };
}

IC void FillSprite_Circle(UIQuads& quads, const Fvector& pos, const float width, const float length, u32 color)
{
    const Fvector& T = Device.vCameraTop;
    const Fvector& R = Device.vCameraRight;
    Fvector Vr, Vt;
    Vr.x = R.x * width;
    Vr.y = R.y * width;
    Vr.z = R.z * width;
    Vt.x = T.x * length;
    Vt.y = T.y * length;
    Vt.z = T.z * length;

    Fvector a, b, c, d;
    a.sub(Vt, Vr);
    b.add(Vt, Vr);
    c.invert(a);
    d.invert(b);

    const Fbox2 t_crcl = g_tracers->on_sheet(g_tracers->flash_from, g_tracers->flash_to);

    const auto corner = [&](const Fvector& at, float u, float v) -> UIVertex
    { return {at.x + pos.x, at.y + pos.y, at.z + pos.z, color, u, v}; };
    quads.Quad(corner(d, t_crcl.min.x, t_crcl.max.y), corner(a, t_crcl.min.x, t_crcl.min.y),
        corner(c, t_crcl.max.x, t_crcl.max.y), corner(b, t_crcl.max.x, t_crcl.min.y));
}

IC void FillSprite_Line(UIQuads& quads, const Fvector& pos, const Fvector& dir, const float width, const float length, u32 color)
{
    const Fvector& T = dir;
    Fvector R;
    R.crossproduct(T, Device.vCameraDirection).normalize_safe();

    Fvector Vr, Vt;
    Vr.x = R.x * width;
    Vr.y = R.y * width;
    Vr.z = R.z * width;

    Vt.x = T.x * length;
    Vt.y = T.y * length;
    Vt.z = T.z * length;

    Fvector a, b, c, d;
    a.sub(Vt, Vr);
    b.add(Vt, Vr);
    c.invert(a);
    d.invert(b);

    const Fbox2 t_tracer = g_tracers->on_sheet(g_tracers->streak_from, g_tracers->streak_to);

    const auto corner = [&](const Fvector& at, float u, float v) -> UIVertex
    { return {at.x + pos.x, at.y + pos.y, at.z + pos.z, color, u, v}; };
    quads.Quad(corner(d, t_tracer.min.x, t_tracer.max.y), corner(a, t_tracer.min.x, t_tracer.min.y),
        corner(c, t_tracer.max.x, t_tracer.max.y), corner(b, t_tracer.max.x, t_tracer.min.y));
}

void CTracer::Render(UIQuads& quads, const Fvector& pos, const Fvector& center, const Fvector& dir, float length,
    float width, u8 colorID, float speed, bool bActor)
{
    if (GEnv.Render->ViewBase.testSphere_dirty((Fvector&)center, length * .5f))
    {
        R_ASSERT(colorID < m_aColors.size());

        if (bActor)
        {
            float k_speed = speed / g_tracers->flash_speed;

            FillSprite_Circle(
                quads, pos, k_speed * width * m_circle_size_k, k_speed * width * m_circle_size_k, m_aColors[colorID]);
        }

        FillSprite_Line(quads, center, dir, width * .5f, length * .5f, m_aColors[colorID]);
    }
}
