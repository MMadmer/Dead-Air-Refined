// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "EffectPainter.h"
#include "EffectMeshes.h"
#include "EffectVolumes.h"
#include "da_snow_gpu.h"
#include "da_temporal.h"
#include "da_wind_local.h"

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

    da_snow_gpu::Compute pass, ribbons;
    EffectCard card; // the particles that live on the video card
    bool has_card = false;
    std::vector<ref_cs> card_shaders;
    std::vector<EffectCard::RibbonDrawing> card_ribbons; // of this frame
    da_snow_gpu::Buffer draws, records, ribbon_draws, points, quads;
    gvk::Buffer* vertices = nullptr;
    gvk::UnorderedAccessView* vertices_uav = nullptr;
    u32 capacity = 0; // of `vertices`, sprites
    ref_geom geometry;

    ~Gpu()
    {
        drop_vertices();
        for (da_snow_gpu::Buffer* const buffer : {&draws, &records, &ribbon_draws, &points, &quads})
            buffer->destroy();
        pass.destroy();
        ribbons.destroy();
        card.Destroy();
    }

    bool create()
    {
        if (!pass.create("da_effect_sprites", {}) || !ribbons.create("da_effect_ribbons", {}))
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

    static bool room(da_snow_gpu::Buffer& buffer, const size_t count, const u32 stride)
    {
        return count <= buffer.capacity || buffer.reserve(std::bit_ceil(u32(count)), stride, false);
    }

    bool reserve(const u32 sprites)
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
        return true;
    }
};

// The sprites of one renderer of one effect in this frame.
class EffectPainter::Sprites final : public dxRender_Visual
{
public:
    const Gpu* gpu = nullptr;
    u32 first = 0, count = 0; // sprites, or the draws whose arguments the video card writes
    enum class Of : u8
    {
        Processor,
        CardSprites,
        CardRibbons,
    } of = Of::Processor;
    u32 cull = 0;
    bool in_hand = false;

    Sprites() { Type = MT_PARTICLE_EFFECT; }

    void Render(CBackend& cmd_list, float, bool) override
    {
        const HandsView hands(cmd_list, in_hand);
        cmd_list.set_xform_world(Fidentity);
        cmd_list.set_Geometry(gpu->geometry._get());
        cmd_list.set_CullMode(cull);
        if (of != Of::Processor)
            cmd_list.RenderIndirect(of == Of::CardSprites ? gpu->card.Arguments() : gpu->card.RibbonArguments(), first * EffectCard::args_bytes, count);
        for (u32 done = 0; done < count && of == Of::Processor; done += Gpu::quads_in_draw)
        {
            const u32 quads = std::min(count - done, Gpu::quads_in_draw);
            cmd_list.Render(gvk::PT_TRIANGLELIST, (first + done) * 4, 0, quads * 4, 0, quads * 2);
        }
        cmd_list.set_CullMode(CULL_CCW);
    }
};

EffectPainter::EffectPainter() : m_meshes(std::make_unique<EffectMeshes>()), m_volumes(std::make_unique<EffectVolumes>()) {}
EffectPainter::~EffectPainter() { Destroy(); }

void EffectPainter::Create()
{
    m_gpu = xr_new<Gpu>();
    if (!m_gpu->create() || !m_meshes->Create())
    {
        Msg("! Effects are not drawn: the shader da_effect_sprites.cs, da_effect_ribbons.cs or da_effect_meshes.cs is missing or does not compile");
        xr_delete(m_gpu);
    }
    else if (!m_gpu->has_card)
        Msg("! Effects that live on the video card are not drawn: a shader da_effect_sort_*.cs or da_effect_card_*.cs is missing or does not compile");
    if (m_gpu && !m_volumes->Create())
        Msg("! The volumes and sheets of effects are not drawn: a shader da_effect_volume*.* or da_effect_sheet.cs is missing or does not compile");
}

void EffectPainter::Destroy()
{
    m_sprites.clear();
    m_sprite_draws = 0;
    m_fires.clear();
    m_lights.Clear();
    m_meshes->Destroy();
    m_volumes->Destroy();
    m_decals.clear();
    m_show = nullptr;
    m_records = m_quads = 0;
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
    const bool on_surfaces = drawn.renderer->shown == effects::Shown::Decal;
    const std::string shader(settings.text("shader", on_surfaces ? "effects\\wallmark" : "particles\\blend")), texture(settings.text("texture"));
    if (texture.empty())
        Msg("! [effects] '%s': a renderer of '%s' names no texture, nothing of it is drawn", drawn.effect->name.c_str(), drawn.emitter->name.c_str());
    else if (const auto ready = m_ready.find(std::format("{}\n{}", shader, texture)); ready != m_ready.end())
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
    // How many metres before a surface a particle begins to be lost.
    const float soft = settings.number("soft", -1);
    const u32 softness = soft < 0 ? 0 : soft < 1e-3f ? 0xffff : clampr(iFloor(16 / soft + 0.5f), 1, 0xffff);
    it.draw = {1, 1, 1, softness << 1 | u32(settings.truth("blended", false)), 1, 0, {1, 1}};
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
    m_records = m_quads = 0;
    m_sprite_draws = 0;
    m_decals.clear();
    std::erase_if(m_materials, [](const auto& known) { return known.second.of.expired(); });
    if (m_gpu)
    {
        m_gpu->card_ribbons.clear();
        take_sprites(show);
        EffectCard* const card = m_gpu->has_card ? &m_gpu->card : nullptr;
        m_meshes->Take(show, card, dt);
        m_volumes->Take(show, card, [&](const effects::Drawn& of) {
            const Material& material = material_of(of);
            return EffectVolumes::Cloth{material.shader, material.cull};
        });
    }
    take_decals(show);
    m_lights.Take(show, Device.vCameraPosition);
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
        fire->visual->Follow(record.place(), record.cells[6] >> 16, of.fade, dt);
    }
    std::erase_if(m_fires, [](const Fire& fire) { return !fire.shown; });
}

EffectPainter::Draw EffectPainter::draw_of(const Material& material, const float fade)
{
    Draw draw = material.draw;
    (material.fades == Material::Fades::Size ? draw.fade_size : draw.fade_alpha) = fade;
    if (material.fades == Material::Fades::Color)
        draw.fade_color = fade;
    return draw;
}

EffectPainter::Sprites& EffectPainter::next_visual(const effects::Drawn& of, const Material& material)
{
    if (m_sprite_draws == m_sprites.size())
        m_sprites.push_back(std::make_unique<Sprites>());
    Sprites& visual = *m_sprites[m_sprite_draws++];
    visual.gpu = m_gpu;
    visual.of = Sprites::Of::Processor;
    visual.first = of.first;
    visual.count = of.count;
    visual.cull = material.cull;
    visual.in_hand = of.in_hand;
    visual.shader = material.shader;
    visual.vis.box.set(of.bounds.least, of.bounds.greatest);
    visual.vis.box.getsphere(visual.vis.sphere.P, visual.vis.sphere.R);
    return visual;
}

// Those of the processor, the pieces of ribbons, then the same of the video card: so they lie among the vertices.
void EffectPainter::take_sprites(const effects::Show& show)
{
    const auto drawn = show.drawn(effects::Shown::Sprites), ribbons = show.drawn(effects::Shown::Ribbon);
    const effects::card::Sight& sight = show.sight();
    m_draws.resize(drawn.size());
    u32 card_draws = 0;
    for (u32 i = 0; i < drawn.size(); ++i)
    {
        const effects::Drawn& of = drawn[i];
        const bool on_card = of.drawing != effects::no_slot;
        if (on_card ? !m_gpu->has_card : !of.count)
            continue;
        const Material& material = material_of(of);
        if (!material.shader)
            continue;
        m_draws[i] = draw_of(material, of.fade);
        Sprites& visual = next_visual(of, material);
        if (on_card)
        {
            visual.of = Sprites::Of::CardSprites;
            visual.first = card_draws;
            visual.count = EffectCard::DrawsOf(sight.drawings[of.drawing]);
            card_draws += visual.count;
            m_drawings.push_back(of.drawing);
        }
        else
            m_records = std::max(m_records, of.first + of.count);
    }
    m_ribbon_draws.resize(ribbons.size());
    u32 card_quads = 0, card_ribbon_draws = 0;
    for (u32 i = 0; i < ribbons.size(); ++i)
    {
        const effects::Drawn& of = ribbons[i];
        const bool on_card = of.drawing != effects::no_slot;
        if (on_card ? !m_gpu->has_card : !of.count)
            continue;
        const Material& material = material_of(of);
        if (!material.shader)
            continue;
        m_ribbon_draws[i] = draw_of(material, of.fade);
        Sprites& visual = next_visual(of, material);
        if (on_card)
        {
            const EffectCard::RibbonDrawing& ribbon = m_gpu->card_ribbons.emplace_back(of.drawing, i, card_quads, effects::RibbonShape(of.renderer->settings));
            const u32 quads = EffectCard::QuadsOf(sight.drawings[of.drawing], ribbon.shape);
            visual.of = Sprites::Of::CardRibbons;
            visual.first = card_ribbon_draws;
            visual.count = EffectCard::RibbonDrawsOf(quads);
            card_ribbon_draws += visual.count;
            card_quads += quads;
        }
        else
        {
            visual.first += m_records;
            m_quads = std::max(m_quads, of.first + of.count);
        }
    }
    // The buffers grow here: the drawing threads only read them.
    const u32 all = m_records + m_quads + (m_drawings.empty() ? 0 : sight.records) + card_quads;
    const bool done = !all || (m_gpu->reserve(all) && Gpu::room(m_gpu->draws, m_draws.size(), sizeof(Draw)) &&
        Gpu::room(m_gpu->records, m_records, sizeof(effects::Record)) && Gpu::room(m_gpu->ribbon_draws, m_ribbon_draws.size(), sizeof(Draw)) &&
        Gpu::room(m_gpu->points, m_quads ? show.records(effects::Shown::Ribbon).size() : 0, sizeof(effects::Record)) &&
        Gpu::room(m_gpu->quads, m_quads, sizeof(effects::RibbonQuad)) &&
        (!card_draws || m_gpu->card.ReserveDraws(HW.get_context(CHW::IMM_CTX_ID), card_draws)) &&
        (!card_ribbon_draws || m_gpu->card.ReserveRibbonDraws(HW.get_context(CHW::IMM_CTX_ID), card_ribbon_draws)));
    if (!done)
    {
        m_records = m_quads = m_sprite_draws = 0;
        m_drawings.clear();
        m_gpu->card_ribbons.clear();
    }
}

void EffectPainter::take_decals(const effects::Show& show)
{
    const auto records = show.records(effects::Shown::Decal);
    for (const effects::Drawn& of : show.drawn(effects::Shown::Decal))
    {
        if (!of.count)
            continue;
        const Material& material = material_of(of);
        if (!material.shader)
            continue;
        const auto& frames = material.draw;
        for (const effects::Record& record : records.subspan(of.first, of.count))
        {
            const Fmatrix place = EffectMeshes::place_of(record, 0.5f);
            const float strength = std::min(record.half(9, 1), 1.f) * of.fade;
            if (strength <= 1e-3f || !(place.i.square_magnitude() > 0 && place.j.square_magnitude() > 0 && place.k.square_magnitude() > 0))
                continue;
            EffectDecal& decal = m_decals.emplace_back(&material.shader, DecalBox{place.i, place.j, place.k, place.c}, strength);
            decal.part.set(0, 0, 1, 1);
            if (frames.frame_count)
            {
                const u32 frame = u32(std::max(record.half(7, 1), 0.f)) % frames.frame_count;
                decal.part.set(float(frame % frames.frame_columns) * frames.frame_size.x, float(frame / frames.frame_columns) * frames.frame_size.y,
                    frames.frame_size.x, frames.frame_size.y);
            }
            decal.tint.set(record.half(8, 0), record.half(8, 1), record.half(9, 0), 0);
        }
    }
}

void EffectPainter::Expand(CBackend& cmd_list)
{
    const Scene last = m_scene;
    if (last.frame != Device.dwFrame)
        m_scene = {Device.dwFrame, RImplementation.Target->rt_Position->dwWidth, RImplementation.Target->rt_Position->dwHeight, Device.mView, Device.mProject};
    if (!m_gpu || !m_show || m_is_expanded)
        return;
    m_is_expanded = true;
    Gpu& gpu = *m_gpu;
    const auto groups = [](const u32 count) { return (count + Gpu::sprites_in_group - 1) / Gpu::sprites_in_group; };
    if (m_records || !m_drawings.empty())
        gpu.draws.upload(cmd_list, m_draws.data(), u32(m_draws.size()));
    if (m_records)
    {
        gpu.records.upload(cmd_list, m_show->records(effects::Shown::Sprites).data(), m_records);
        da_snow_gpu::dispatch(cmd_list, gpu.pass, groups(m_records), 1, 1, {{0, gpu.draws.srv}, {1, gpu.records.srv}}, {gpu.vertices_uav},
            [&] { cmd_list.set_c("da_effect_records", float(m_records), 0.f, 0.f, 0.f); });
    }
    if (m_quads || !gpu.card_ribbons.empty())
        gpu.ribbon_draws.upload(cmd_list, m_ribbon_draws.data(), u32(m_ribbon_draws.size()));
    if (m_quads)
    {
        const auto points = m_show->records(effects::Shown::Ribbon);
        gpu.points.upload(cmd_list, points.data(), u32(points.size()));
        gpu.quads.upload(cmd_list, m_show->quads().data(), m_quads);
        da_snow_gpu::dispatch(cmd_list, gpu.ribbons, groups(m_quads), 1, 1, {{0, gpu.ribbon_draws.srv}, {1, gpu.points.srv}, {2, gpu.quads.srv}},
            {gpu.vertices_uav}, [&] {
                cmd_list.set_c("da_effect_records", float(m_quads), float(m_records), 0.f, 0.f);
                cmd_list.set_c("da_effect_eye", Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, 0.f);
            });
    }

    m_meshes->Expand(cmd_list);
    bool card_is_done = false;
    if (gpu.has_card)
    {
        // The particles of the video card live on whether they are seen or not.
        effects::card::Keeper& keeper = g_pGamePersistent->Effects().player().keeper();
        gvk::Context* const context = HW.get_context(cmd_list.context_id);
        gpu.card.Hear(context, keeper);
        EffectCard::Surroundings around;
        if (last.frame + 1 == Device.dwFrame && last.width == m_scene.width && last.height == m_scene.height)
        {
            around.scene = RImplementation.Target->rt_Position->pTexture->get_SRView();
            around.view = last.view;
            around.project = last.project;
            around.width = last.width;
            around.height = last.height;
        }
        around.air = da_wind_air_view();
        around.air_place = da_wind_air_place();
        gpu.card.Surround(around);
        const effects::card::Sight& sight = m_show->sight();
        const u32 behind = m_records + m_quads;
        const EffectCard::Eye eye{m_show->eye(), m_show->size_at_one(), m_show->forward(), 0};
        card_is_done = gpu.card.Run(context, keeper) &&
            ((m_drawings.empty() && gpu.card_ribbons.empty() && !m_meshes->HasCard() && !m_volumes->HasCard()) || (gpu.card.Look(context, sight) &&
                (m_drawings.empty() || gpu.card.Expand(context, sight, m_drawings, gpu.draws.srv, gpu.vertices_uav, behind)) &&
                gpu.card.ExpandRibbons(context, sight, gpu.card_ribbons, u32(m_ribbon_draws.size()), eye, gpu.ribbon_draws.srv, gpu.vertices_uav,
                    behind + (m_drawings.empty() ? 0 : sight.records)) &&
                m_meshes->ExpandCard(cmd_list, gpu.card)));
        if (!card_is_done)
            gpu.card.DrawNothing(context);
    }
    m_volumes->Expand(cmd_list, card_is_done);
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
    m_meshes->List(graph);
    m_volumes->List(graph);
    if (!graph.o.is_main_pass)
        return;
    for (const Fire& fire : m_fires)
        if (fire.visual && !fire.visual->is_over() && RImplementation.HOM.visible(fire.visual->vis.box))
            graph.add_part({fire.visual.get(), nullptr, Fidentity}, nullptr);
}
} // namespace xray::render
