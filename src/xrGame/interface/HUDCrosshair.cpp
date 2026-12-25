// HUDCrosshair.cpp:  крестик прицела, отображающий текущую дисперсию
//
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#include "interface/HUDCrosshair.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/UIQuads.h"
#include "xrEngine/CustomHUD.h"

namespace
{
// The four strokes round the centre, `from` and `to` pixels away from it: two ends a line.
void cross_strokes(UIVertex (&ends)[8], const Fvector2& centre, float from, float to, u32 color)
{
    const auto at = [&](float x, float y) -> UIVertex { return {centre.x + x, centre.y + y, 0.f, color, 0.f, 0.f}; };
    const UIVertex strokes[] = {
        at(0.f, from), at(0.f, to), at(0.f, -from), at(0.f, -to), at(from, 0.f), at(to, 0.f), at(-from, 0.f), at(-to, 0.f)};
    std::copy(std::begin(strokes), std::end(strokes), ends);
}
} // namespace

CHUDCrosshair::CHUDCrosshair()
{
    hShader->create("hud" DELIMITER "crosshair");
    radius = 0;
}

CHUDCrosshair::~CHUDCrosshair() {}
void CHUDCrosshair::Load()
{
    //все размеры в процентах от длины экрана
    //длина крестика
    cross_length_perc = pSettings->r_float(HUD_CURSOR_SECTION, "cross_length");
    min_radius_perc = pSettings->r_float(HUD_CURSOR_SECTION, "min_radius");
    max_radius_perc = pSettings->r_float(HUD_CURSOR_SECTION, "max_radius");
    cross_color = pSettings->r_fcolor(HUD_CURSOR_SECTION, "cross_color").get();
}

//выставляет radius от min_radius до max_radius
void CHUDCrosshair::SetDispersion(float disp)
{
    Fvector4 r;
    Fvector R = {VIEWPORT_NEAR * _sin(disp), 0.f, VIEWPORT_NEAR};
    Device.mProject.transform(r, R);

    Fvector2 scr_size{ float(Device.dwWidth), float(Device.dwHeight) };
    float radius_pixels = _abs(r.x) * scr_size.x / 2.0f;
    target_radius = radius_pixels;
}

#ifdef DEBUG
void CHUDCrosshair::SetFirstBulletDispertion(float fbdisp)
{
    Fvector4 r;
    Fvector R = {VIEWPORT_NEAR * _sin(fbdisp), 0.f, VIEWPORT_NEAR};
    Device.mProject.transform(r, R);

    Fvector2 scr_size{ float(Device.dwWidth), float(Device.dwHeight) };
    fb_radius = _abs(r.x) * scr_size.x / 2.0f;
}

BOOL g_bDrawFirstBulletCrosshair = FALSE;

void CHUDCrosshair::OnRenderFirstBulletDispertion()
{
    VERIFY(g_bRendering);

    Fvector2 scr_size{ float(Device.dwWidth), float(Device.dwHeight) };
    Fvector2 center{ scr_size.x / 2.0f, scr_size.y / 2.0f };

    u32 fb_cross_color = color_rgba(255, 0, 0, 255); // red

    float cross_length = /*cross_length_perc*/ 0.008f * scr_size.x;
    float min_radius = min_radius_perc * scr_size.x;
    float max_radius = max_radius_perc * scr_size.x;

    clamp(target_radius, min_radius, max_radius);

    float x_min = min_radius + fb_radius;
    float x_max = x_min + cross_length;

    UIVertex strokes[8];
    cross_strokes(strokes, center, x_min, x_max, fb_cross_color);
    GEnv.UIRender->DrawLines(*hShader, strokes, UI().m_currentPointType);

    const UIVertex point[] = {{center.x - 0.5f, center.y, 0, fb_cross_color, 0, 0}, {center.x + 0.5f, center.y, 0, fb_cross_color, 0, 0}};
    GEnv.UIRender->DrawLines(*hShader, point, UI().m_currentPointType);
}
#endif

extern std::atomic<bool> g_bRendering;
void CHUDCrosshair::OnRender()
{
    VERIFY(g_bRendering);

    Fvector2 scr_size{ float(Device.dwWidth), float(Device.dwHeight) };
    Fvector2 center{ scr_size.x / 2.0f, scr_size.y / 2.0f };

    // hud_crosshair_dot replaces the four strokes with a centre dot, plus a ring that carries
    // the spread the strokes would have shown. With the dynamic crosshair off the spread never
    // moves, so the ring says nothing and is left out.
    const bool dot_reticle = !!psHUD_Flags.test(HUD_CROSSHAIR_DOT);

    float cross_length = cross_length_perc * scr_size.x;
    float min_radius = min_radius_perc * scr_size.x;
    float max_radius = max_radius_perc * scr_size.x;

    clamp(target_radius, min_radius, max_radius);

    float x_min = min_radius + radius;
    float x_max = x_min + cross_length;

    if (dot_reticle)
    {
        constexpr u32 dot_segments = 16;

        // A line list would give a one pixel dash, so the dot is a triangle fan. Its radius
        // follows the screen width and never falls below a pixel, otherwise it disappears at
        // high modes. Half alpha keeps it from covering what the player is aiming at.
        const float dot_radius = _max(1.0f, scr_size.x * 0.0008f);

        // cross_color is tuned for thin strokes; the same value over a filled dot and a band
        // reads far brighter, so the reticle takes a darker shade of it.
        constexpr float dot_shade = 0.65f;
        const u32 dot_color = color_rgba(u32(color_get_R(cross_color) * dot_shade),
            u32(color_get_G(cross_color) * dot_shade), u32(color_get_B(cross_color) * dot_shade), 128);

        UIVertex dot[dot_segments + 1];
        for (u32 segment = 0; segment <= dot_segments; ++segment)
        {
            const float angle = PI_MUL_2 * float(segment) / float(dot_segments);
            dot[segment] = {center.x + dot_radius * _cos(angle), center.y + dot_radius * _sin(angle), 0, dot_color, 0, 0};
        }

        UIQuads quads;
        quads.Fan({center.x, center.y, 0, dot_color, 0, 0}, dot);
        quads.Draw(hShader, UI().m_currentPointType);

        // The ring sits where the strokes start, so it grows and shrinks exactly like they do.
        if (psHUD_Flags.test(HUD_CROSSHAIR_DYNAMIC) && x_min > dot_radius)
        {
            // A hairline loop reads as an artefact against bright geometry, so the ring is a
            // band. Both edges dissolve through smoothstep alpha - that is what stands in for
            // antialiasing here, since the UI pass has none - and the segment count follows the
            // radius so a wide ring does not turn into a polygon.
            constexpr u32 fade_bands = 4;
            constexpr u32 ring_alpha = 64;
            const float band_width = dot_radius * (4.0f / 3.0f);
            const float edge_width = _max(1.0f, dot_radius * 0.5f);
            const u32 ring_segments_adaptive = u32(clampr(x_min * 0.6f, 48.0f, 256.0f));

            const auto push_band = [&](float inner, float outer, u32 inner_alpha, u32 outer_alpha)
            {
                const u32 inner_color = subst_alpha(dot_color, inner_alpha);
                const u32 outer_color = subst_alpha(dot_color, outer_alpha);

                const auto edge = [&](u32 segment)
                {
                    const float angle = PI_MUL_2 * float(segment) / float(ring_segments_adaptive);
                    const float c = _cos(angle), s = _sin(angle);
                    return std::pair<UIVertex, UIVertex>{{center.x + inner * c, center.y + inner * s, 0, inner_color, 0, 0},
                        {center.x + outer * c, center.y + outer * s, 0, outer_color, 0, 0}};
                };
                auto from = edge(0);
                for (u32 segment = 1; segment <= ring_segments_adaptive; ++segment)
                {
                    const auto to = edge(segment);
                    quads.Quad(from.first, from.second, to.first, to.second);
                    from = to;
                }
            };

            push_band(x_min - edge_width, x_min, 0, ring_alpha);
            push_band(x_min, x_min + band_width, ring_alpha, ring_alpha);

            for (u32 band = 0; band < fade_bands; ++band)
            {
                const float t_inner = float(band) / float(fade_bands);
                const float t_outer = float(band + 1) / float(fade_bands);
                const auto smoothstep = [](float t) { return t * t * (3.0f - 2.0f * t); };

                push_band(x_min + band_width + band_width * t_inner, x_min + band_width + band_width * t_outer,
                    u32(ring_alpha * (1.0f - smoothstep(t_inner))), u32(ring_alpha * (1.0f - smoothstep(t_outer))));
            }

            quads.Draw(hShader, UI().m_currentPointType);
        }
    }
    else
    {
        UIVertex strokes[8];
        cross_strokes(strokes, center, x_min, x_max, cross_color);
        GEnv.UIRender->DrawLines(*hShader, strokes, UI().m_currentPointType);
    }

    if (!fsimilar(target_radius, radius))
    {
        // here was crosshair innertion emulation
        radius = target_radius;
    };
#ifdef DEBUG
    if (g_bDrawFirstBulletCrosshair)
        OnRenderFirstBulletDispertion();
#endif
}
