// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "EffectPainter.h"
#include "EffectCard.h"
#include "da_snow_gpu.h"
#include "da_temporal.h"

#include "xrCore/Hitches.h"
#include "xrEngine/EffectStage.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"

#include <bit>
#include <format>

extern float psHUD_FOV;

namespace xray::render
{
namespace
{
void apply_texgen(CBackend& cmd_list, const Fmatrix& to_clip)
{
    const Fmatrix to_texture =
    {
        {0.5f, 0.0f, 0.0f}, 0.0f,
        {0.0f, -0.5f, 0.0f}, 0.0f,
        {0.0f, 0.0f, 1.0f}, 0.0f,
        {0.5f, 0.5f, 0.0f}, 1.0f
    };
    Fmatrix both;
    both.mul(to_texture, to_clip);
    cmd_list.set_c("mVPTexgen", both);
}

// What is held in the hands is seen through the projection of the hands. Lives as long as the draw.
class HandsView
{
    CBackend& m_cmd;
    const Fmatrix m_project;
    const bool m_on;

public:
    HandsView(CBackend& cmd_list, const bool on) : m_cmd(cmd_list), m_project(cmd_list.xforms.m_p), m_on(on)
    {
        if (!on)
            return;
        Fmatrix project, full;
        project.build_projection(deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, HUD_VIEWPORT_NEAR, env::frame().weather.far_plane);
        // Jittered like the rest of the scene the temporal pass resolves.
        project = da_jitter_project(project);
        full.mul(project, cmd_list.xforms.m_v);
        cmd_list.set_xform_project(project);
        RImplementation.rmNear(cmd_list);
        apply_texgen(cmd_list, full);
    }
    ~HandsView()
    {
        if (!m_on)
            return;
        RImplementation.rmNormal(m_cmd);
        m_cmd.set_xform_project(m_project);
        apply_texgen(m_cmd, m_cmd.xforms.m_vp);
    }
};
} // namespace

struct EffectPainter::Gpu
{
    static constexpr u32 sprite_bytes = 4 * sizeof(FVF::LIT_FLIP);
    static constexpr u32 sprites_in_group = 64; // [numthreads] of da_effect_sprites.cs
    static constexpr u32 quads_in_draw = EffectCard::quads_in_piece; // the indices of QuadIB

    da_snow_gpu::Compute pass;
    EffectCard card; // the particles that live on the video card
    bool has_card = false;
    std::vector<ref_cs> card_shaders;
    da_snow_gpu::Buffer draws, records;
    gvk::Buffer* vertices = nullptr;
    gvk::UnorderedAccessView* vertices_uav = nullptr;
    u32 capacity = 0; // of `vertices`, sprites
    ref_geom geometry;

    ~Gpu()
    {
        drop_vertices();
        draws.destroy();
        records.destroy();
        pass.destroy();
        card.Destroy();
    }

    bool create()
    {
        if (!pass.create("da_effect_sprites", {}))
            return false;
        has_card = card.Create([this](const pcstr name) -> gvk::ComputeShader* {
            string_path file;
            strconcat(file, name, ".cs");
            if (!da_snow_gpu::shader_exists(file))
                return nullptr;
            const ref_cs& shader = card_shaders.emplace_back(RImplementation.Resources->_CreateCS(name));
            return shader ? shader->sh : nullptr;
        });
        return true;
    }

    void drop_vertices()
    {
        geometry.destroy();
        da_snow_gpu::release(vertices_uav);
        da_snow_gpu::release(vertices);
        capacity = 0;
    }

    bool reserve(const u32 draw_count, const u32 sprites)
    {
        if (sprites > capacity)
        {
            drop_vertices();
            const u32 grown = std::bit_ceil(std::max(sprites, 4096u));
            gvk::BufferDesc desc{};
            desc.ByteWidth = grown * sprite_bytes;
            desc.Usage = gvk::USAGE_DEFAULT;
            desc.BindFlags = gvk::BIND_UNORDERED_ACCESS | gvk::BIND_VERTEX_BUFFER;
            desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
            gvk::UnorderedAccessViewDesc view{};
            view.Format = gvk::FORMAT_R32_TYPELESS;
            view.ViewDimension = gvk::UAV_DIMENSION_BUFFER;
            view.Buffer.Flags = gvk::BUFFER_UAV_FLAG_RAW;
            view.Buffer.NumElements = desc.ByteWidth / 4;
            if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &vertices)) || !vertices ||
                gvk::Failed(HW.pDevice->CreateUnorderedAccessView(vertices, &view, &vertices_uav)))
            {
                drop_vertices();
                return false;
            }
            geometry.create(FVF::F_LIT_FLIP, vertices, RImplementation.QuadIB);
            capacity = grown;
        }
        const auto room = [](da_snow_gpu::Buffer& buffer, const u32 count, const u32 stride) {
            return count <= buffer.capacity || buffer.reserve(std::bit_ceil(count), stride, false);
        };
        if (room(draws, draw_count, sizeof(Draw)) && room(records, sprites, sizeof(effects::Record)))
            return true;
        drop_vertices();
        return false;
    }
};

// The sprites of one renderer of one effect in this frame.
class EffectPainter::Sprites final : public dxRender_Visual
{
public:
    const Gpu* gpu = nullptr;
    u32 first = 0, count = 0; // sprites, or the draws whose arguments the video card writes
    bool on_card = false;
    u32 cull = 0;
    bool in_hand = false;

    Sprites() { Type = MT_PARTICLE_EFFECT; }

    void Render(CBackend& cmd_list, float, bool) override
    {
        const HandsView hands(cmd_list, in_hand);
        cmd_list.set_xform_world(Fidentity);
        cmd_list.set_Geometry(gpu->geometry._get());
        cmd_list.set_CullMode(cull);
        if (on_card)
            cmd_list.RenderIndirect(gpu->card.Arguments(), first * EffectCard::args_bytes, count);
        for (u32 done = 0; done < count && !on_card; done += Gpu::quads_in_draw)
        {
            const u32 quads = std::min(count - done, Gpu::quads_in_draw);
            cmd_list.Render(gvk::PT_TRIANGLELIST, (first + done) * 4, 0, quads * 4, 0, quads * 2);
        }
        cmd_list.set_CullMode(CULL_CCW);
    }
};

EffectPainter::EffectPainter() = default;
EffectPainter::~EffectPainter() { Destroy(); }

void EffectPainter::Create()
{
    m_gpu = xr_new<Gpu>();
    if (!m_gpu->create())
    {
        Msg("! Effects are not drawn: the shader da_effect_sprites.cs is missing or does not compile");
        xr_delete(m_gpu);
    }
    else if (!m_gpu->has_card)
        Msg("! Effects that live on the video card are not drawn: a shader da_effect_sort_*.cs or da_effect_card_*.cs is missing or does not compile");
}

void EffectPainter::Destroy()
{
    m_sprites.clear();
    m_sprite_draws = 0;
    m_fires.clear();
    m_show = nullptr;
    m_records = 0;
    m_drawings.clear();
    m_materials.clear();
    m_ready.clear();
    xr_delete(m_gpu);
}

void EffectPainter::Prepare()
{
    for (const auto& [shader, texture] : g_pGamePersistent->Effects().bank().old_materials())
    {
        ref_shader& ready = m_ready[std::format("{}\n{}", shader, texture)];
        if (!ready)
            ready.create(shader.c_str(), texture.c_str());
        if (ready)
            RImplementation.Resources->AskForTextures(*ready);
    }
}

const EffectPainter::Material& EffectPainter::material_of(const effects::Drawn& drawn)
{
    Material& it = m_materials[drawn.renderer];
    if (!it.of.expired())
        return it;

    const effects::Settings& settings = drawn.renderer->settings;
    const Hitches::Scope work(Hitches::Work::Particles, drawn.effect->name.c_str());
    it = {.of = drawn.effect->weak_from_this()};
    const std::string shader(settings.text("shader", "particles\\alpha_blend")), texture(settings.text("texture"));
    if (const auto ready = m_ready.find(std::format("{}\n{}", shader, texture)); ready != m_ready.end())
        it.shader = ready->second;
    else
        it.shader.create(shader.c_str(), texture.c_str());

    const ref_selement& element = it.shader ? it.shader->E[SE_R2_NORMAL_HQ] : ref_selement{};
    if (element && !element->passes.empty() && element->passes[0]->state)
    {
        gvk::BlendDesc desc;
        StateUtils::ResetDescription(desc);
        element->passes[0]->state->state_code.UpdateDesc(desc);
        const auto& [on, source, destination, op, source_alpha, destination_alpha, op_alpha, mask] = desc.RenderTarget[0];
        if (on && op == gvk::BLEND_OP_ADD)
        {
            if (source == gvk::BLEND_SRC_ALPHA && (destination == gvk::BLEND_INV_SRC_ALPHA || destination == gvk::BLEND_ONE))
                it.fades = Material::Fades::Alpha;
            else if (source == gvk::BLEND_ONE && destination == gvk::BLEND_ONE)
                it.fades = Material::Fades::Color;
        }
    }
    const std::string_view cull = settings.text("cull", "none");
    it.cull = cull == "front" ? CULL_CCW : cull == "back" ? CULL_CW : CULL_NONE;
    it.draw = {1, 1, 1, settings.truth("blended", false), 1, 0, {1, 1}};
    if (const effects::Setting* const frames = settings.find("frames"); frames && frames->width >= 2)
    {
        it.draw.frame_columns = std::max(u32(frames->number[0]), 1u);
        it.draw.frame_count = std::max(u32(frames->number[1]), 1u);
        const u32 rows = (it.draw.frame_count + it.draw.frame_columns - 1) / it.draw.frame_columns;
        it.draw.frame_size = {frames->width > 2 ? frames->number[2] : 1.f / float(it.draw.frame_columns),
            frames->width > 3 ? frames->number[3] : 1.f / float(rows)};
    }
    return it;
}

void EffectPainter::Take(const effects::Show& show, const float dt)
{
    m_show = &show;
    m_is_expanded = false;
    m_drawings.clear();
    m_records = 0;
    m_sprite_draws = 0;
    std::erase_if(m_materials, [](const auto& known) { return known.second.of.expired(); });
    if (m_gpu)
        take_sprites(show);
    take_fires(show, dt);
}

void EffectPainter::take_fires(const effects::Show& show, const float dt)
{
    for (Fire& fire : m_fires)
        fire.shown = false;
    const auto records = show.records(effects::Shown::Volume);
    for (const effects::Drawn& of : show.drawn(effects::Shown::Volume))
    {
        if (!of.count)
            continue;
        auto fire = std::ranges::find_if(m_fires, [&](const Fire& it) { return it.whose == of.handle && it.of == of.emitter; });
        if (fire == m_fires.end())
        {
            const FirePreset* const preset = FirePreset::find(shared_str(std::string(of.renderer->settings.text("fluid")).c_str()));
            m_fires.push_back({of.handle, of.emitter, preset ? std::make_unique<FluidFire>(*preset, shared_str(of.effect->name.c_str())) : nullptr});
            fire = m_fires.end() - 1;
        }
        fire->shown = true;
        if (!fire->visual)
            continue;
        // The record of a volume (Show.cpp): the place, the radius, the colour, then the glow, whose second number is how
        // long the fire has been going out.
        const effects::Record& record = records[of.first];
        const Fvector place{std::bit_cast<float>(record.cells[0]), std::bit_cast<float>(record.cells[1]), std::bit_cast<float>(record.cells[2])};
        fire->visual->Follow(place, record.cells[6] >> 16, of.fade, dt);
    }
    std::erase_if(m_fires, [](const Fire& fire) { return !fire.shown; });
}

void EffectPainter::take_sprites(const effects::Show& show)
{
    const auto drawn = show.drawn(effects::Shown::Sprites);
    const effects::card::Sight& sight = show.sight();
    m_draws.resize(drawn.size());
    for (u32 i = 0, card_draws = 0; i < drawn.size(); ++i)
    {
        const effects::Drawn& of = drawn[i];
        const bool on_card = of.drawing != effects::no_slot;
        if (on_card ? !m_gpu->has_card : !of.count)
            continue;
        const Material& material = material_of(of);
        if (!material.shader)
            continue;
        Draw& draw = m_draws[i] = material.draw;
        (material.fades == Material::Fades::Size ? draw.fade_size : draw.fade_alpha) = of.fade;
        if (material.fades == Material::Fades::Color)
            draw.fade_color = of.fade;

        if (m_sprite_draws == m_sprites.size())
            m_sprites.push_back(std::make_unique<Sprites>());
        Sprites& visual = *m_sprites[m_sprite_draws++];
        visual.gpu = m_gpu;
        visual.on_card = on_card;
        if (on_card)
        {
            const u32 draws = EffectCard::DrawsOf(sight.drawings[of.drawing]);
            visual.first = card_draws;
            visual.count = draws;
            card_draws += draws;
            m_drawings.push_back(of.drawing);
        }
        else
        {
            visual.first = of.first;
            visual.count = of.count;
            m_records = std::max(m_records, of.first + of.count);
        }
        visual.cull = material.cull;
        visual.in_hand = of.in_hand;
        visual.shader = material.shader;
        visual.vis.box.set(of.bounds.least, of.bounds.greatest);
        visual.vis.box.getsphere(visual.vis.sphere.P, visual.vis.sphere.R);
    }
    // The buffers grow here: the drawing threads only read them.
    const u32 of_card = m_drawings.empty() ? 0 : sight.records;
    if (m_records + of_card && !m_gpu->reserve(u32(m_draws.size()), m_records + of_card))
    {
        m_records = m_sprite_draws = 0;
        m_drawings.clear();
    }
}

void EffectPainter::Expand(CBackend& cmd_list)
{
    if (!m_gpu || !m_show || m_is_expanded)
        return;
    m_is_expanded = true;
    Gpu& gpu = *m_gpu;
    if (m_records || !m_drawings.empty())
        gpu.draws.upload(cmd_list, m_draws.data(), u32(m_draws.size()));
    if (m_records)
    {
        gpu.records.upload(cmd_list, m_show->records(effects::Shown::Sprites).data(), m_records);
        da_snow_gpu::dispatch(cmd_list, gpu.pass, (m_records + Gpu::sprites_in_group - 1) / Gpu::sprites_in_group, 1, 1,
            {{0, gpu.draws.srv}, {1, gpu.records.srv}}, {gpu.vertices_uav},
            [&] { cmd_list.set_c("da_effect_records", float(m_records), 0.f, 0.f, 0.f); });
    }
    if (!gpu.has_card)
        return;

    // The particles of the video card live on whether they are seen or not.
    effects::card::Keeper& keeper = g_pGamePersistent->Effects().player().keeper();
    gvk::Context* const context = HW.get_context(cmd_list.context_id);
    gpu.card.Hear(context, keeper);
    const bool done = gpu.card.Run(context, keeper) &&
        (m_drawings.empty() || (gpu.card.Look(context, m_show->sight()) &&
            gpu.card.Expand(context, m_show->sight(), m_drawings, gpu.draws.srv, gpu.vertices_uav, m_records)));
    if (!done)
        for (u32 i = 0; i < m_sprite_draws; ++i)
            if (m_sprites[i]->on_card)
                m_sprites[i]->count = 0;
}

void EffectPainter::List(R_dsgraph_structure& graph) const
{
    if (!psDeviceFlags.test(rsDrawParticles))
        return;
    for (u32 i = 0; i < m_sprite_draws; ++i)
    {
        Sprites& visual = *m_sprites[i];
        if (graph.o.is_main_pass)
        {
            if (!visual.in_hand && !RImplementation.HOM.visible(visual.vis.box))
                continue;
        }
        else
        {
            const ShaderElement* const caster = visual.shader->E[SE_R2_SHADOW]._get();
            u32 planes = graph.o.view_frustum.getMask();
            if (visual.in_hand || !caster || caster->flags.bStrictB2F ||
                graph.o.view_frustum.testSphere(visual.vis.sphere.P, visual.vis.sphere.R, planes) == fcvNone)
                continue;
        }
        const ScenePart part{&visual, nullptr, Fidentity};
        graph.add_part(part, nullptr);
    }
    if (!graph.o.is_main_pass)
        return;
    for (const Fire& fire : m_fires)
        if (fire.visual && !fire.visual->is_over() && RImplementation.HOM.visible(fire.visual->vis.box))
            graph.add_part({fire.visual.get(), nullptr, Fidentity}, nullptr);
}
} // namespace xray::render
