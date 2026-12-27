// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "da_far_lights.h"

namespace xray::render
{
namespace
{
struct FarLights
{
    xr_vector<FarLight> shown;
    ref_geom geom;
    ref_shader shader;
} far_lights;

constexpr float least_radius = 1.75f; // pixels of the scene: a smaller point would come and go from frame to frame
constexpr float before_it = 0.5f;     // metres: the point stands before the one who carries it
} // namespace

void da_far_lights_level_load()
{
    far_lights.geom.create(FVF::F_LIT, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    far_lights.shader.create("da_far_light");
}

void da_far_lights_show(const std::span<const FarLight> lights) { far_lights.shown.assign(lights.begin(), lights.end()); }

void da_far_lights_draw(CBackend& cmd)
{
    if (far_lights.shown.empty())
        return;
    const Fvector& eye = Device.vCameraPosition;
    const float pixel_at_one = 2.f * tanf(deg2rad(Device.fFOV) * 0.5f) / float(Device.dwRenderHeight);

    const u32 quads = u32(far_lights.shown.size()), stride = far_lights.geom->vb_stride;
    u32 offset;
    FVF::LIT* corner = static_cast<FVF::LIT*>(RImplementation.Vertex.Lock(quads * 4, stride, offset));
    for (const FarLight& light : far_lights.shown)
    {
        Fvector place = light.place, across = light.across, along = light.along;
        float bright = 1.f;
        if (across.square_magnitude() <= 0.f)
        {
            const Fvector to_eye = Fvector().sub(eye, place);
            const float distance = to_eye.magnitude(), radius = std::max(light.radius, distance * pixel_at_one * least_radius);
            bright = light.radius / radius;
            if (distance > before_it)
                place.mad(to_eye, before_it / distance);
            across.mul(Device.vCameraRight, radius);
            along.mul(Device.vCameraTop, radius);
        }
        const u32 color = color_rgba_f(light.color.x * bright, light.color.y * bright, light.color.z * bright, 1.f);
        (corner++)->set(Fvector().add(place, across).sub(along), color, 1.f, -1.f);
        (corner++)->set(Fvector().add(place, across).add(along), color, 1.f, 1.f);
        (corner++)->set(Fvector().sub(place, across).sub(along), color, -1.f, -1.f);
        (corner++)->set(Fvector().sub(place, across).add(along), color, -1.f, 1.f);
    }
    RImplementation.Vertex.Unlock(quads * 4, stride);

    cmd.set_xform_world(Fidentity);
    cmd.set_Geometry(far_lights.geom);
    cmd.set_Shader(far_lights.shader);
    cmd.set_CullMode(CULL_NONE);
    cmd.Render(gvk::PT_TRIANGLELIST, offset, 0, quads * 4, 0, quads * 2);
    cmd.set_CullMode(CULL_CCW);
}

void da_far_lights_destroy() { far_lights = {}; }
} // namespace xray::render
