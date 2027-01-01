// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Lit particles, after DOOM Eternal (its particles take the sun with its shadow, the ambient and the local lights;
// shaders/r3/particle.vs): the blended particles - smoke, dust, steam, mist - were drawn at their authored colour in
// any light, so they glowed grey in the night and under every roof. These are the constants its vertex shader needs; the
// local lights come from the world light grid (da_light_grid.h).

#include "stdafx.h"

#include "Layers/Vulkan/Deferred/da_particle_light.h"
#include "Layers/Vulkan/Render/da_scene_light.h"
#include "Layers/Vulkan/Render/ResourceManager.h"
#include "xrCore/Tuning.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"

namespace xray::render
{
namespace
{
// The last frame a lit particle was drawn on: only the lit particles' shaders take this binder.
u32 g_seen = 0;

struct LitParticles
{
    u32 kept{};

    void Read(const Tuning::Section& in) { in(kept, "kept"); }
};
const Tuning::Table<LitParticles> g_lit_particles{"engine_lit_particles"};

class cl_da_particle_light : public R_draw_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        g_seen = Device.dwFrame;
        cmd_list.set_c(C, ps_r__particle_light ? 1.f : 0.f, da_froxel_frame().frame == Device.dwFrame ? 1.f : 0.f, 0.f, 0.f);
    }
} binder_da_particle_light;

// The QA views' switch for every particle; unlike da_particle_light it keeps no froxel volume alive.
class cl_da_particle_qa : public R_frame_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, float(ps_r__particle_light), 0.f, 0.f, 0.f); }
} binder_da_particle_qa;

// The scene's own light terms as combine_1 takes them (r4_rendertarget_phase_combine.cpp): the sun light's colour with a
// lightning flash in it, the sky's tint (2 x env_color x the hemi scale, w the weathers' blend) and the ambient (2 x
// ambient x its scale).
class cl_da_particle_sun : public R_draw_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const light* sun = (light*)RImplementation.Lights.sun._get();
        const float clouds = frame_target()->cloud_sun_visibility;
        Fvector color = Fvector().mul(env::frame().lightning.sun, ps_r2_sun_lumscale);
        if (sun)
            color.add({sun->color.r, sun->color.g, sun->color.b});
        cmd_list.set_c(C, color.x, color.y, color.z, clouds);
    }
} binder_da_particle_sun;

class cl_da_particle_env : public R_frame_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        cmd_list.set_c(C, da_scene_env());
    }
} binder_da_particle_env;

class cl_da_particle_amb : public R_frame_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override
    {
        const Fvector4 ambient = da_scene_ambient();
        cmd_list.set_c(C, ambient.x, ambient.y, ambient.z, 2.f * ps_r2_sun_lumscale_amb);
    }
} binder_da_particle_amb;

// The froxel volume's mapping, for the vertex shader that reads it (the volume's own passes set it themselves).
class cl_da_froxel_grid : public R_draw_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, da_froxel_frame().grid); }
} binder_da_froxel_grid;

class cl_da_froxel_range : public R_draw_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, da_froxel_frame().range); }
} binder_da_froxel_range;

class cl_da_froxel_ray : public R_draw_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, da_froxel_frame().ray); }
} binder_da_froxel_ray;
} // namespace

bool da_particle_light_wanted()
{
    // For a while past the last lit particle: a puff that comes back into view finds the volume still there.
    return ps_r__particle_light && g_seen && Device.dwFrame <= g_seen + g_lit_particles->kept;
}

void da_particle_light_register(CResourceManager& resources)
{
    resources.RegisterConstantSetup("da_particle_light", &binder_da_particle_light);
    resources.RegisterConstantSetup("da_particle_qa", &binder_da_particle_qa);
    resources.RegisterConstantSetup("da_particle_sun", &binder_da_particle_sun);
    resources.RegisterConstantSetup("da_particle_env", &binder_da_particle_env);
    resources.RegisterConstantSetup("da_particle_amb", &binder_da_particle_amb);
    resources.RegisterConstantSetup("da_froxel_grid", &binder_da_froxel_grid);
    resources.RegisterConstantSetup("da_froxel_range", &binder_da_froxel_range);
    resources.RegisterConstantSetup("da_froxel_ray", &binder_da_froxel_ray);
}
} // namespace xray::render
