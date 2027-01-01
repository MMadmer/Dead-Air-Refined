#include "stdafx.h"
#include "ThunderboltRender.h"

#include "xrCore/Tuning.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/thunderbolt.h"
#include "LensFlareRender.h"

namespace xray::render
{
namespace
{
// configs\engine\lightning.ltx.
struct LightningRibbon
{
    float half_width, farthest;

    void Read(const Tuning::Section& in)
    {
        in(half_width, "half_width");
        in(farthest, "farthest");
    }
};
const Tuning::Table<LightningRibbon> g_lightning_ribbon{"engine_lightning_ribbon"};

constexpr u32 channel_vertices = u32(std::tuple_size_v<decltype(env::Discharge::channel)>);

// A place of the discharge as it is drawn: what is farther than the picture goes stands at its end, the same way.
Fvector shown(const Fvector& pos)
{
    const Fvector& eye = Device.vCameraPosition;
    const float distance = pos.distance_to(eye), farthest = env::frame().weather.far_plane * g_lightning_ribbon->farthest;
    return distance > farthest ? Fvector().lerp(eye, pos, farthest / distance) : pos;
}

// Of a line of the channel: every piece a quad that faces the eye and shares its ends with the next ones. `across` goes
// from -1 to 1 over the ribbon.
FVF::LIT* draw_line(FVF::LIT* pv, const env::Discharge::Vertex* line, const Fvector* at, u32 count, u32 color, float light)
{
    const Fvector& eye = Device.vCameraPosition;
    const float half_width = g_lightning_ribbon->half_width;
    const auto side = [&](u32 i)
    {
        Fvector along, to;
        along.sub(at[std::min(i + 1, count - 1)], at[i ? i - 1 : 0]);
        to.sub(at[i], eye);
        const float width = to.magnitude() * half_width * line[i].width;
        return Fvector().crossproduct(along, to).normalize_safe().mul(width);
    };
    Fvector from = side(0);
    for (u32 i = 0; i + 1 < count; ++i)
    {
        const Fvector to = side(i + 1);
        const float light_from = line[i].light * light, light_to = line[i + 1].light * light;
        (pv++)->set(Fvector().sub(at[i], from), color, -1.f, light_from);
        (pv++)->set(Fvector().sub(at[i + 1], to), color, -1.f, light_to);
        (pv++)->set(Fvector().add(at[i], from), color, 1.f, light_from);
        (pv++)->set(Fvector().add(at[i + 1], to), color, 1.f, light_to);
        from = to;
    }
    return pv;
}
} // namespace

CThunderboltRender::CThunderboltRender()
{
    geom.create(FVF::F_LIT, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    channel.create("da_lightning");
}

void CThunderboltRender::Copy(IThunderboltRender& _in) { *this = *(CThunderboltRender*)&_in; }

void CThunderboltRender::Render(CEffect_Thunderbolt& owner)
{
    const SThunderboltDesc& bolt = *owner.Bolt();
    const env::Discharge& now = owner.Discharge();
    const Fvector& color = owner.Color();
    const float light = std::max({color.x, color.y, color.z});
    if (light <= EPS)
        return;

    const u32 vertices = env::Discharge::trunk_vertices + now.branch_count * env::Discharge::branch_vertices;
    Fvector at[channel_vertices];
    for (u32 i = 0; i < vertices; ++i)
        at[i] = shown(now.channel[i].pos);

    // How many vertices of a line the channel has come down to.
    const float reach = now.Reach(owner.Share());
    const auto reached = [&](u32 first, u32 count)
    {
        u32 n = 0;
        while (n < count && now.channel[first + n].way <= reach)
            ++n;
        return n;
    };

    u32 offset;
    FVF::LIT* const start = static_cast<FVF::LIT*>(RImplementation.Vertex.Lock(vertices * 4, geom->vb_stride, offset));
    FVF::LIT* pv = start;
    const u32 tint = color_rgba_f(color.x / light, color.y / light, color.z / light, 1.f);
    u32 first = 0;
    for (u32 line = 0; line <= now.branch_count; ++line)
    {
        const u32 count = line ? env::Discharge::branch_vertices : env::Discharge::trunk_vertices;
        pv = draw_line(pv, &now.channel[first], &at[first], reached(first, count), tint, light);
        first += count;
    }
    const u32 quads = u32(pv - start) / 4;
    RImplementation.Vertex.Unlock(vertices * 4, geom->vb_stride);

    RCache.set_xform_world(Fidentity);
    RCache.set_Geometry(geom);
    if (quads)
    {
        RCache.set_Shader(channel);
        RCache.set_CullMode(CULL_NONE);
        RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, quads * 4, 0, quads * 2);
        RCache.set_CullMode(CULL_CCW);
    }

    // The authored glows, where the channel leaves the cloud and in the middle of it, as large as the channel is long.
    const Fvector& eye = Device.vCameraPosition;
    const Fvector &top = at[0], &bottom = at[env::Discharge::trunk_vertices - 1];
    const float distance = top.distance_to(eye);
    const float length = Fvector().sub(top, eye).normalize_safe().distance_to(Fvector().sub(bottom, eye).normalize_safe()) * distance;
    const auto glow = [&](const SThunderboltDesc::SFlare& flare, const Fvector& pos)
    {
        const u32 value = iFloor(clampr(flare.fOpacity * light, 0.f, 1.f) * 255.f);
        const u32 c = color_rgba(value, value, value, value);
        Fvector x, y;
        x.mul(Device.vCameraRight, flare.fRadius.x * length);
        y.mul(Device.vCameraTop, -flare.fRadius.y * length);
        FVF::LIT* quad = static_cast<FVF::LIT*>(RImplementation.Vertex.Lock(4, geom->vb_stride, offset));
        (quad++)->set(Fvector().add(pos, x).sub(y), c, 0.f, 0.f);
        (quad++)->set(Fvector().add(pos, x).add(y), c, 0.f, 1.f);
        (quad++)->set(Fvector().sub(pos, x).sub(y), c, 1.f, 0.f);
        (quad++)->set(Fvector().sub(pos, x).add(y), c, 1.f, 1.f);
        RImplementation.Vertex.Unlock(4, geom->vb_stride);
        RCache.set_Shader(static_cast<const CFlareRender&>(*flare.m_pFlare).hShader._get());
        // (The sun's shader is theirs, which asks no depth.)
        RCache.set_Z(TRUE);
        RCache.set_ZFunc(gvk::CMP_LESSEQUAL);
        RCache.Render(gvk::PT_TRIANGLELIST, offset, 0, 4, 0, 2);
    };
    glow(*bolt.m_GradientTop, top);
    glow(*bolt.m_GradientCenter, at[env::Discharge::trunk_vertices / 2]);
}
} // namespace xray::render
