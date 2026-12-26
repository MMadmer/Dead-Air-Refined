// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Draws what the effects show (xrEffects/Play/Show.h). The records of a frame go to the video card once, a compute pass turns
// each sprite into the four vertices any shader of particles reads, and every renderer of every effect is a visual of the
// scene's graph: sorted, distorted and shaded as the shader it names says.
#pragma once

#include "EffectLights.h"
#include "FBasicVisual.h"
#include "da_decal_marks.h"
#include "da_fire.h"
#include "xrEffects/Play/Show.h"

namespace xray::render
{
struct R_dsgraph_structure;
class EffectMeshes;
class EffectVolumes;

// A particle that lies on what the G-buffer holds, for one frame (da_decals.cpp).
struct EffectDecal
{
    const ref_shader* look;
    DecalBox box;
    float strength;
    Fvector4 part, tint; // DecalInstance
};

class EffectPainter
{
public:
    // What the compute pass is told of a draw; da_effect_sprites.cs has the same.
    struct Draw
    {
        float fade_color, fade_alpha, fade_size;
        u32 seen; // da_effect_sprites.h: blended into the next frame of the texture, and how soft it is near surfaces
        u32 frame_columns, frame_count; // no frames when there are none
        Fvector2 frame_size;
    };
    static_assert(sizeof(Draw) == 32);

private:
    struct Material
    {
        std::weak_ptr<const effects::Effect> of; // whose renderer it is: the address may be another's later
        ref_shader shader;
        enum class Fades : u8
        {
            Size,  // what neither lies over the picture nor is added to it has no colour that is nothing: it shrinks
            Alpha,
            Color,
        } fades = Fades::Size;
        u32 cull = 0;
        Draw draw{};
    };
    // A simulated fire goes on while its effect shows it.
    struct Fire
    {
        effects::Handle whose;
        const effects::Emitter* of;
        std::unique_ptr<FluidFire> visual; // none when the preset is not known
        bool shown;
    };
    class Sprites;
    struct Gpu;

    std::unordered_map<const effects::Renderer*, Material> m_materials;
    std::unordered_map<std::string, ref_shader> m_ready; // of the old definitions, by their shaders and textures
    xr_vector<std::unique_ptr<Sprites>> m_sprites;
    u32 m_sprite_draws = 0;
    xr_vector<Fire> m_fires;
    EffectLights m_lights;
    std::unique_ptr<EffectMeshes> m_meshes;
    std::unique_ptr<EffectVolumes> m_volumes;
    xr_vector<EffectDecal> m_decals;
    xr_vector<Draw> m_draws, m_ribbon_draws;
    xr_vector<u32> m_drawings; // of the sight, those of particles that live on the video card
    const effects::Show* m_show = nullptr;
    u32 m_records = 0, m_quads = 0; // sprites, then pieces of ribbons
    bool m_is_expanded = false;
    struct Scene // the geometry's camera
    {
        u32 frame = 0, width = 0, height = 0;
        Fmatrix view, project;
    } m_scene;
    Gpu* m_gpu = nullptr;

    const Material& material_of(const effects::Drawn& drawn);
    Sprites& next_visual(const effects::Drawn& of, const Material& material);
    static Draw draw_of(const Material& material, float fade);
    void take_sprites(const effects::Show& show);
    void take_decals(const effects::Show& show);
    void take_fires(const effects::Show& show, float dt);

public:
    EffectPainter();
    EffectPainter(const EffectPainter&) = delete;
    EffectPainter& operator=(const EffectPainter&) = delete;
    ~EffectPainter();

    void Create();
    void Destroy();
    // The shaders of the effects the game had before are made, and their textures asked for.
    void Prepare();

    // The effects' stage of the frame is over. What is shown stays as it is until the next one.
    void Take(const effects::Show& show, float dt);
    // On the immediate context, before anything draws.
    void Expand(CBackend& cmd_list);
    std::span<const EffectLight> Lights() const { return m_lights.All(); }
    std::span<const EffectDecal> Decals() const { return m_decals; }
    // What of it a view sees, to its graph. Any thread.
    void List(R_dsgraph_structure& graph) const;
};
} // namespace xray::render
