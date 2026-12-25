#include "StdAfx.h"
#include "level/Tracer.h"
#include "xrEngine/Render.h"

#include "Include/xrRender/UIShader.h"
#include "xrUICore/UIQuads.h"
#include "xrCore/_fbox2.h"

CTracer::CTracer()
{
    cpcstr sh_name = READ_IF_EXISTS(pSettings, r_string, "bullet_manager", "tracer_shader", "effects\\bullet_tracer");
    cpcstr tx_name = READ_IF_EXISTS(pSettings, r_string, "bullet_manager", "tracer_texture", "fx\\fx_tracer_weapons");
    m_circle_size_k = pSettings->read_if_exists<float>("bullet_manager", "fire_circle_k", 2.0f);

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

    Fbox2 t_crcl;
    t_crcl.min.set(32.0f / 64.0f, 0.0f);
    t_crcl.max.set(1.0f, 32.0f / 512.0f);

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

    Fbox2 t_tracer;
    t_tracer.min.set(0.0f, 1.0f);
    t_tracer.max.set(16.0f / 64.0f, 0.0f);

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
            float k_speed = speed / 1000.0f;

            FillSprite_Circle(
                quads, pos, k_speed * width * m_circle_size_k, k_speed * width * m_circle_size_k, m_aColors[colorID]);
        }

        FillSprite_Line(quads, center, dir, width * .5f, length * .5f, m_aColors[colorID]);
    }
}
