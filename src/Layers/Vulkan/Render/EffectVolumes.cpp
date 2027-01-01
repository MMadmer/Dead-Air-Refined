// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "EffectVolumes.h"
#include "FrameAPI.h"
#include "HandsView.h"
#include "light.h"

#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "xrCore/Tuning.h"
#include "xrEngine/EffectStage.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <optional>

namespace xray::render
{
namespace
{
constexpr u32 sheet_vertex_bytes = 32; // da_effect_sheet.cs
constexpr u32 quads_in_draw = EffectCard::quads_in_piece;

// The vertices of a level that has no light maps.
const VertexElement sheet_vertex[] = {
    {0, 0, gvk::DECLTYPE_FLOAT3, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_POSITION, 0},
    {0, 12, gvk::DECLTYPE_COLOR, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_NORMAL, 0},
    {0, 16, gvk::DECLTYPE_COLOR, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TANGENT, 0},
    {0, 20, gvk::DECLTYPE_COLOR, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_BINORMAL, 0},
    {0, 24, gvk::DECLTYPE_COLOR, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_COLOR, 0},
    {0, 28, gvk::DECLTYPE_SHORT2, gvk::DECLMETHOD_DEFAULT, gvk::DECLUSAGE_TEXCOORD, 0},
    gvk::DECL_END()};

Fvector4 with(const Fvector& v, const float w) { return {v.x, v.y, v.z, w}; }

constexpr pcstr shadow_name = "$user$da_smoke", smoke_name = "$user$da_smoke_air";
constexpr gvk::Format shadow_format = gvk::FORMAT_R16G16B16A16_FLOAT;

struct VolumeLook
{
    shared_str detail_texture;
    float detail_size, lobe, edges;
    std::array<float, 4> ray_step;
    std::array<u32, 4> all_rays_below;

    void Read(const Tuning::Section& in)
    {
        in(detail_texture, "detail_texture");
        in(detail_size, "detail_size");
        in(lobe, "lobe");
        in(edges, "edges");
        in(ray_step, "ray_step", 0.05f, 100.f);
        in(all_rays_below, "all_rays_below");
    }
};
const Tuning::Table<VolumeLook> g_volume_look{"engine_effect_volumes"};

struct VolumeShadow
{
    std::array<u32, 4> casters;
    std::array<float, 4> least_size;
    std::array<u32, 4> map_side;
    u32 kept;

    void Read(const Tuning::Section& in)
    {
        in(casters, "casters");
        in(least_size, "least_size", 1e-4f, 1000.f);
        in(map_side, "map_side", 1, 4096);
        in(kept, "kept", 1);
    }
};
const Tuning::Table<VolumeShadow> g_volume_shadow{"engine_effect_volumes_shadow"};

u32 quality_of_effects() { return u32(std::clamp(ps_effects_quality, 0, 3)); }

// What the volumes of a frame have cast, for all who read it.
struct Cast
{
    u32 frame = u32(-1);
    Fmatrix to_map = smoke::nowhere();
    bool in_air = false;

    bool now() const { return frame == Device.dwFrame; }
} last_cast;

class ShadowMatrix final : public R_draw_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, last_cast.now() ? last_cast.to_map : smoke::nowhere()); }
} shadow_matrix;

class SmokeInAir final : public R_draw_setup
{
    void setup(CBackend& cmd_list, R_constant* C) override { cmd_list.set_c(C, last_cast.now() && last_cast.in_air ? 1.f : 0.f, 0.f, 0.f, 0.f); }
} smoke_in_air;
} // namespace

class EffectVolumes::Pass final : public IBlender
{
    static constexpr size_t most_writes = 4; // of one pass

    const pcstr m_name;
    const std::vector<std::pair<pcstr, pcstr>> m_textures;
    ref_shader m_shader;

    void Compile(CBlender_Compile& c) override
    {
        IBlender::Compile(c);
        if (c.iElement > 0)
            return;
        c.r_ComputePass(m_name);
        for (const auto& [name, texture] : m_textures)
            c.r_Texture(name, texture);
        for (const pcstr sampler : {"smp_nofilter", "smp_rtlinear", "smp_linear"})
            c.r_SamplerState(sampler);
        c.r_End();
    }

public:
    Pass(const pcstr name, std::vector<std::pair<pcstr, pcstr>> textures) : m_name(name), m_textures(std::move(textures)) {}
    LPCSTR getComment() override { return "INTERNAL: volumes of effects"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }

    bool make()
    {
        if (!da_snow_gpu::shader_exists(std::format("{}.cs", m_name).c_str()))
            return false;
        m_shader.create(this, std::format("r2" DELIMITER "{}", m_name).c_str());
        return m_shader && m_shader->E[0] && !m_shader->E[0]->passes.empty() && m_shader->E[0]->passes[0]->cs && m_shader->E[0]->passes[0]->cs->sh;
    }

    void run(CBackend& cmd_list, const std::array<u32, 3>& groups, const std::initializer_list<gvk::ShaderResourceView*> reads,
        const std::initializer_list<gvk::UnorderedAccessView*> writes, const std::function<void()>& constants) const
    {
        cmd_list.set_Shader(&*m_shader);
        constants();
        u32 slot = 0;
        for (gvk::ShaderResourceView* const read : reads)
            cmd_list.set_Resource(gvk::Stage::CS, slot++, read);
        VERIFY(writes.size() <= most_writes);
        std::array<gvk::UnorderedAccessView*, most_writes> bound{};
        std::ranges::copy(writes, bound.begin());
        std::array<u32, most_writes> kept;
        kept.fill(~0u);
        gvk::Context* const context = HW.get_context(cmd_list.context_id);
        context->CSSetUnorderedAccessViews(0, u32(writes.size()), bound.data(), kept.data());
        cmd_list.Compute(groups[0], groups[1], groups[2]);
        bound.fill(nullptr);
        context->CSSetUnorderedAccessViews(0, u32(writes.size()), bound.data(), kept.data());
        for (slot = 0; slot < reads.size(); ++slot)
            cmd_list.set_Resource(gvk::Stage::CS, slot, nullptr);
    }
};

class EffectVolumes::Volume final : public CRenderVisual
{
public:
    EffectVolumes* owner = nullptr;
    effects::GridBox box{};
    std::array<u32, 3> cells{}, bricks{};
    bool on_card = false, in_hand = false;
    u32 records = 0; // where they begin
    float fade = 1;
    float crisp = 0;
    Fvector4 media{}, detail{}, absorb{};

    Volume() { Type = MT_PARTICLE_EFFECT; }
    void Render(CBackend& cmd_list, float, bool) override
    {
        const HandsView hands(cmd_list, in_hand);
        owner->draw(cmd_list, *this);
    }
    float metres() const { return box.x.magnitude() / float(cells[0]); } // of a cell

    // The part of the picture it is in: all of it when the camera is among its corners, none when it is before them all.
    Irect rect(const Fmatrix& to_clip, const u32 width, const u32 height) const
    {
        Fvector2 least{flt_max, flt_max}, greatest{-flt_max, -flt_max};
        u32 behind = 0;
        for (u32 corner = 0; corner < 8; ++corner)
        {
            Fvector p = box.corner;
            for (const auto& [bit, edge] : {std::pair{1u, &box.x}, {2u, &box.y}, {4u, &box.z}})
                if (corner & bit)
                    p.add(*edge);
            Fvector4 clip;
            to_clip.transform(clip, p);
            if (clip.w < 0.05f)
            {
                ++behind;
                continue;
            }
            // transform() has divided by w.
            least.min(Fvector2{clip.x, clip.y});
            greatest.max(Fvector2{clip.x, clip.y});
        }
        if (behind)
            return behind == 8 ? Irect{}.set(0, 0, 0, 0) : Irect{}.set(0, 0, int(width), int(height));
        const auto pixel = [](const float of_one, const u32 size) { return std::clamp(of_one, 0.f, 1.f) * float(size); };
        return Irect{}.set(int(pixel(least.x * 0.5f + 0.5f, width)), int(pixel(0.5f - greatest.y * 0.5f, height)),
            int(std::ceil(pixel(greatest.x * 0.5f + 0.5f, width))), int(std::ceil(pixel(0.5f - least.y * 0.5f, height))));
    }

    // The nearest and the farthest of it along the view.
    std::pair<float, float> depths(const Fmatrix& view) const
    {
        const auto along = [&](const Fvector& way) { return way.x * view.i.z + way.y * view.j.z + way.z * view.k.z; };
        float least = along(box.corner) + view.c.z, greatest = least;
        for (const Fvector* const edge : {&box.x, &box.y, &box.z})
            (along(*edge) < 0 ? least : greatest) += along(*edge);
        return {least, greatest};
    }
};

class EffectVolumes::Sheet final : public CRenderVisual
{
public:
    const EffectVolumes* owner = nullptr;
    std::array<u32, 2> cells{};
    u32 bricks = 0;
    bool on_card = false, in_hand = false;
    u32 records = 0, first = 0; // the first quad
    float fade = 1;
    u32 cull = 0;

    Sheet() { Type = MT_NORMAL; }
    u32 quads() const { return (cells[0] - 1) * (cells[1] - 1); }

    void Render(CBackend& cmd_list, float, bool) override
    {
        cmd_list.set_xform_world(Fidentity);
        cmd_list.set_Geometry(owner->m_geometry._get());
        cmd_list.set_CullMode(cull);
        for (u32 done = 0; done < quads(); done += quads_in_draw)
        {
            const u32 count = std::min(quads() - done, quads_in_draw);
            cmd_list.Render(gvk::PT_TRIANGLELIST, (first + done) * 4, 0, count * 4, 0, count * 2);
        }
        cmd_list.set_CullMode(CULL_CCW);
    }
};

template <typename Of>
void EffectVolumes::Texture<Of>::drop()
{
    da_snow_gpu::release(write);
    da_snow_gpu::release(read);
    da_snow_gpu::release(made);
}

EffectVolumes::EffectVolumes() = default;
EffectVolumes::~EffectVolumes() { Destroy(); }

bool EffectVolumes::Create()
{
    const std::vector<std::pair<pcstr, pcstr>> lights{{"s_froxel_cur", "$user$da_froxel_cur"}, {"s_da_smoke", shadow_name},
        {"s_tonemap", r2_RT_luminance_cur}, {"env_s0", r2_T_envs0}, {"env_s1", r2_T_envs1}, {"s_da_lights", "$user$da_lights"}, {"s_da_light_grid", "$user$da_light_grid"}};
    const auto make = [](std::unique_ptr<Pass>& pass, const pcstr name, const std::vector<std::pair<pcstr, pcstr>>& textures) {
        pass = std::make_unique<Pass>(name, textures);
        return pass->make();
    };
    const bool made = make(m_fill, "da_effect_volume_fill", {}) && make(m_light, "da_effect_volume_light", lights) && make(m_mix, "da_effect_volume_mix", {}) &&
        make(m_march, "da_effect_volume_march", {{"s_position", r2_RT_P}, {"s_cloud_detail", g_volume_look->detail_texture.c_str()}}) &&
        make(m_shade, "da_effect_volume_shade", {}) && make(m_air, "da_effect_volume_air", {}) && make(m_weave, "da_effect_sheet", {});
    if (made)
    {
        m_shadow.placeholder(shadow_name, shadow_format);
        m_paper.create("da_effect_volume");
        m_quad.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
    }
    if (!made || !m_paper)
        Destroy();
    return made && m_paper;
}

void EffectVolumes::Destroy()
{
    m_volumes.clear();
    m_sheets.clear();
    m_volumes_count = m_sheets_count = 0;
    m_show = nullptr;
    m_has_card = m_is_ready = false;
    for (Cells* const cells : {&m_dense, &m_filled, &m_lit, &m_mixed, &m_walls, &m_glows})
        cells->drop();
    m_rays.drop();
    m_depths.drop();
    m_casters.clear();
    drop_smoke();
    m_smoke_named = nullptr;
    m_shadow.destroy();
    m_held = nullptr;
    m_idle = 0;
    m_size = m_glows_size = {};
    m_width = m_height = 0;
    m_fields.destroy();
    m_cloths.destroy();
    drop_quads();
    m_paper = nullptr;
    m_quad.destroy();
    m_fill.reset();
    m_light.reset();
    m_mix.reset();
    m_march.reset();
    m_shade.reset();
    m_air.reset();
    m_weave.reset();
}

bool EffectVolumes::create(Cells& cells, const std::array<u32, 3> size, const gvk::Format format)
{
    cells.drop();
    gvk::Texture3DDesc desc{};
    desc.Width = size[0];
    desc.Height = size[1];
    desc.Depth = size[2];
    desc.MipLevels = 1;
    desc.Format = format;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    return gvk::Succeeded(HW.pDevice->CreateTexture3D(&desc, nullptr, &cells.made)) &&
        gvk::Succeeded(HW.pDevice->CreateShaderResourceView(cells.made, nullptr, &cells.read)) &&
        gvk::Succeeded(HW.pDevice->CreateUnorderedAccessView(cells.made, nullptr, &cells.write));
}

bool EffectVolumes::create(Picture& picture, const u32 width, const u32 height, const gvk::Format format)
{
    picture.drop();
    gvk::Texture2DDesc desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    return gvk::Succeeded(HW.pDevice->CreateTexture2D(&desc, nullptr, &picture.made)) &&
        gvk::Succeeded(HW.pDevice->CreateShaderResourceView(picture.made, nullptr, &picture.read)) &&
        gvk::Succeeded(HW.pDevice->CreateUnorderedAccessView(picture.made, nullptr, &picture.write));
}

bool EffectVolumes::reserve_cells(const std::array<u32, 3>& size)
{
    std::array<u32, 3> wanted;
    for (u32 axis = 0; axis < 3; ++axis)
        wanted[axis] = std::max(m_size[axis], size[axis]);
    if (wanted == m_size)
        return true;
    const auto part = [&](const u32 of) { return std::array{(wanted[0] + of - 1) / of, (wanted[1] + of - 1) / of, (wanted[2] + of - 1) / of}; };
    const bool made = create(m_mixed, wanted, gvk::FORMAT_R16G16B16A16_FLOAT) && create(m_walls, wanted, gvk::FORMAT_R8_UNORM) && create(m_dense, part(2), gvk::FORMAT_R16_FLOAT) &&
        create(m_lit, part(2), gvk::FORMAT_R16G16B16A16_FLOAT) && create(m_filled, part(4), gvk::FORMAT_R16_FLOAT);
    m_size = made ? wanted : std::array<u32, 3>{};
    return made;
}

// What glows is kept apart for those volumes only whose edges are crisp.
bool EffectVolumes::reserve_glows(const std::array<u32, 3>& size)
{
    std::array<u32, 3> wanted;
    for (u32 axis = 0; axis < 3; ++axis)
        wanted[axis] = std::max(m_glows_size[axis], size[axis]);
    if (wanted == m_glows_size)
        return true;
    const bool made = create(m_glows, wanted, gvk::FORMAT_R11G11B10_FLOAT);
    m_glows_size = made ? wanted : std::array<u32, 3>{};
    return made;
}

bool EffectVolumes::reserve_picture(const u32 width, const u32 height)
{
    if (width == m_width && height == m_height)
        return true;
    const bool made = create(m_rays, width, height, gvk::FORMAT_R16G16B16A16_FLOAT) && create(m_depths, width, height, gvk::FORMAT_R32G32_FLOAT);
    m_width = made ? width : 0;
    m_height = made ? height : 0;
    return made;
}

bool EffectVolumes::reserve_shadow(const u32 side)
{
    return (m_shadow.live() && m_shadow.width == side) || m_shadow.create(shadow_name, side, side, shadow_format, true);
}

bool EffectVolumes::reserve_smoke(const u32 width, const u32 height)
{
    if (width == m_smoke_width && height == m_smoke_height)
        return true;
    drop_smoke();
    if (!create(m_smoke, {width, height, smoke::Air::slices}, gvk::FORMAT_R16_FLOAT))
        return false;
    if (!m_smoke_named)
        m_smoke_named = RImplementation.Resources->_CreateTexture(smoke_name);
    m_smoke_named->surface_set(m_smoke.made);
    m_smoke_width = width;
    m_smoke_height = height;
    return true;
}

void EffectVolumes::drop_smoke()
{
    if (m_smoke_named)
        m_smoke_named->surface_set(nullptr);
    m_smoke.drop();
    m_smoke_width = m_smoke_height = 0;
}

void EffectVolumes::drop_quads()
{
    m_geometry.destroy();
    da_snow_gpu::release(m_vertices_write);
    da_snow_gpu::release(m_vertices);
    m_quads_room = 0;
}

bool EffectVolumes::reserve_quads(const u32 quads)
{
    if (quads <= m_quads_room)
        return true;
    drop_quads();
    const u32 room = std::bit_ceil(std::max(quads, 1024u));
    gvk::BufferDesc desc{};
    desc.ByteWidth = room * 4 * sheet_vertex_bytes;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_UNORDERED_ACCESS | gvk::BIND_VERTEX_BUFFER;
    desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
    gvk::UnorderedAccessViewDesc view{};
    view.Format = gvk::FORMAT_R32_TYPELESS;
    view.ViewDimension = gvk::UAV_DIMENSION_BUFFER;
    view.Buffer.Flags = gvk::BUFFER_UAV_FLAG_RAW;
    view.Buffer.NumElements = desc.ByteWidth / 4;
    if (gvk::Failed(HW.pDevice->CreateBuffer(&desc, nullptr, &m_vertices)) || !m_vertices ||
        gvk::Failed(HW.pDevice->CreateUnorderedAccessView(m_vertices, &view, &m_vertices_write)))
    {
        drop_quads();
        return false;
    }
    m_geometry.create(sheet_vertex, m_vertices, RImplementation.QuadIB);
    m_quads_room = room;
    return true;
}

void EffectVolumes::Take(const effects::Show& show, const EffectCard* const card, const FindCloth& find)
{
    m_show = &show;
    m_card = card;
    m_held = nullptr;
    m_has_card = m_is_ready = false;
    m_volumes_count = m_sheets_count = 0;
    m_field_records = m_sheet_records = 0;
    if (!m_weave)
        return;
    const auto next = []<typename Of>(std::vector<std::unique_ptr<Of>>& all, u32& count) -> Of& {
        if (count == all.size())
            all.push_back(std::make_unique<Of>());
        Of& it = *all[count++];
        it.vis.fade = {}; // it was another's in the last frame
        return it;
    };
    const effects::card::Sight& sight = show.sight();
    // Where the records of what is drawn begin; none when there is nothing of it.
    const auto records_of = [&](const effects::Drawn& of, u32& of_processor) -> std::optional<u32> {
        if (of.drawing != effects::no_slot)
        {
            if (!card)
                return {};
            m_has_card = true;
            return sight.drawings[of.drawing].records;
        }
        if (!of.count)
            return {};
        of_processor = std::max(of_processor, of.first + of.count);
        return of.first;
    };
    for (const effects::Drawn& of : show.drawn(effects::Shown::Volume))
    {
        const auto records = records_of(of, m_field_records);
        if (!records)
            continue;
        Volume& it = next(m_volumes, m_volumes_count);
        const effects::Grid& grid = *of.emitter->grid;
        const effects::Settings& settings = of.renderer->settings;
        it.owner = this;
        it.shader = m_paper;
        it.box = of.box;
        it.cells = grid.cells;
        it.bricks = grid.bricks;
        it.on_card = of.drawing != effects::no_slot;
        it.in_hand = of.in_hand;
        it.records = *records;
        it.fade = std::min(of.fade, 1.f);
        const float tile = std::max(settings.number("detail_size", g_volume_look->detail_size), 0.01f);
        it.media = {std::clamp(settings.number("lobe", g_volume_look->lobe), -0.95f, 0.95f), std::max(settings.number("surface", 0), 0.f),
            std::max(settings.number("edges", g_volume_look->edges), 0.f), std::max(settings.number("brightest", 0), 0.f)};
        it.detail = {std::max(settings.number("detail", 0), 0.f), 1 / tile, std::fmod(Device.fTimeGlobal * settings.number("detail_rise", 1) / tile, 64.f),
            settings.number("warms", 0)};
        it.crisp = std::clamp(settings.number("crisp", 1), 1.f, 8.f);
        it.absorb = {0, 0, 0, std::max(settings.number("milky", 1), 0.f)};
        if (const effects::Setting* const absorb = settings.find("absorb"))
            for (u32 i = 0; i < 3; ++i)
                (&it.absorb.x)[i] = std::max(absorb->number[std::min(i, u32(absorb->width) - 1)], 0.f);
        it.vis.box.set(of.bounds.least, of.bounds.greatest);
        it.vis.box.getsphere(it.vis.sphere.P, it.vis.sphere.R);
    }
    u32 quads = 0;
    for (const effects::Drawn& of : show.drawn(effects::Shown::Sheet))
    {
        const effects::Grid& grid = *of.emitter->grid;
        if (grid.cells[0] < 2 || grid.cells[2] < 2)
            continue;
        const Cloth cloth = find(of);
        const auto records = cloth.shader ? records_of(of, m_sheet_records) : std::nullopt;
        if (!records)
            continue;
        Sheet& it = next(m_sheets, m_sheets_count);
        it.owner = this;
        it.shader = cloth.shader;
        it.cull = cloth.cull;
        it.cells = {grid.cells[0], grid.cells[2]};
        it.bricks = grid.bricks[0];
        it.on_card = of.drawing != effects::no_slot;
        it.in_hand = of.in_hand;
        it.records = *records;
        it.fade = of.fade;
        it.first = quads;
        quads += it.quads();
        it.vis.box.set(of.bounds.least, of.bounds.greatest);
        it.vis.box.getsphere(it.vis.sphere.P, it.vis.sphere.R);
    }
    const auto room = [](da_snow_gpu::Buffer& buffer, const u32 records) {
        const u32 words = records * u32(effects::cells_in_record);
        return words <= buffer.capacity || buffer.reserve(std::bit_ceil(words), sizeof(u32), true);
    };
    std::array<u32, 3> greatest{}, crisp{1, 1, 1};
    for (u32 i = 0; i < m_volumes_count; ++i)
        for (u32 axis = 0; axis < 3; ++axis)
        {
            const u32 cells = m_volumes[i]->cells[axis];
            greatest[axis] = std::max(greatest[axis], cells);
            if (m_volumes[i]->crisp > 1)
                crisp[axis] = std::max(crisp[axis], cells);
        }
    if (m_volumes_count && (!room(m_fields, m_field_records) || !reserve_cells(greatest) || !reserve_glows(crisp)))
        m_volumes_count = 0;
    if (quads && (!room(m_cloths, m_sheet_records) || !reserve_quads(quads)))
        m_sheets_count = 0;
}

void EffectVolumes::Expand(CBackend& cmd_list, const bool card_is_done)
{
    m_is_ready = true;
    if (!card_is_done)
        m_has_card = false;
    if (m_volumes_count)
        m_fields.upload(cmd_list, m_show->records(effects::Shown::Volume).data(), m_field_records * u32(effects::cells_in_record));
    cast(cmd_list);
    if (!m_sheets_count)
        return;
    m_cloths.upload(cmd_list, m_show->records(effects::Shown::Sheet).data(), m_sheet_records * u32(effects::cells_in_record));
    for (u32 i = 0; i < m_sheets_count; ++i)
    {
        const Sheet& it = *m_sheets[i];
        if (it.on_card && !m_has_card)
            continue;
        m_weave->run(cmd_list, {(it.cells[0] + 7) / 8, (it.cells[1] + 7) / 8, 1}, {it.on_card ? m_card->Records().read : m_cloths.srv}, {m_vertices_write}, [&] {
            cmd_list.set_c("da_sheet", float(it.records), float(it.bricks), float(it.cells[0]), float(it.cells[1]));
            cmd_list.set_c("da_sheet_to", float(it.first), it.fade, 0.f, 0.f);
        });
    }
}

void EffectVolumes::Register(CResourceManager& resources)
{
    resources.RegisterConstantSetup("m_da_smoke", &shadow_matrix);
    resources.RegisterConstantSetup("da_smoke_air", &smoke_in_air);
}

// Of the volumes in sight, or whose shadow may be, those great enough in the picture. A liquid bends the light more than it
// takes of it: it casts nothing. What is in the hands is seen elsewhere than it is.
void EffectVolumes::find_casters(const smoke::LightSpace& space, const float least)
{
    m_casters.clear();
    if (!m_volumes_count)
        return;
    CFrustum view;
    view.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB);
    for (u32 i = 0; i < m_volumes_count; ++i)
    {
        const Volume& it = *m_volumes[i];
        if (it.media.y > 0 || it.fade <= 0 || it.in_hand || (it.on_card && !m_has_card))
            continue;
        const Fsphere& ball = it.vis.sphere;
        const float size = 2 * ball.R * m_show->size_at_one() / std::max(m_show->eye().distance_to(ball.P), 0.1f);
        if (size > least && smoke::in_sight(ball.P, ball.R, space.along, effects::g_effect_sight->shadow_reach, view.planes, view.p_count))
            m_casters.push_back({i, size, it.metres(), smoke::range_of(it.box, space)});
    }
}

void EffectVolumes::cast(CBackend& cmd_list)
{
    const u32 quality = quality_of_effects(), side = g_volume_shadow->map_side[quality];
    const float least = g_volume_shadow->least_size[quality];

    const light* const sun = static_cast<const light*>(RImplementation.Lights.sun._get());
    const smoke::LightSpace space(sun ? sun->direction : Fvector{0, -1, 0});
    find_casters(space, least);
    smoke::choose(m_casters, g_volume_shadow->casters[quality], smoke::Map::widest(side));
    if (m_casters.empty())
    {
        if (++m_idle == g_volume_shadow->kept)
        {
            if (m_shadow.live())
                m_shadow.placeholder(shadow_name, shadow_format);
            drop_smoke();
        }
        return;
    }
    m_idle = 0;

    smoke::Range covered;
    float finest = flt_max;
    for (const smoke::Caster& it : m_casters)
        if (it.on_map)
        {
            covered.take(it.range);
            finest = std::min(finest, it.metres);
        }
    const bool is_day = sun && std::max({sun->color.r, sun->color.g, sun->color.b}) > 1e-4f;
    const bool on_map = is_day && finest < flt_max && reserve_shadow(side);
    const u32 width = (Device.dwRenderWidth + smoke::Air::tile - 1) / smoke::Air::tile, height = (Device.dwRenderHeight + smoke::Air::tile - 1) / smoke::Air::tile;
    std::optional<DaAirSpan> span = da_air_span();
    if (span && !reserve_smoke(width, height))
        span.reset();
    if (!on_map && !span)
        return;

    CGpuTimerScope gpu(CGpuTimers::EffectVolumes);
    gvk::Context* const context = HW.get_context(cmd_list.context_id);
    constexpr float nothing[4]{};
    if (on_map)
        context->ClearUnorderedAccessViewFloat(m_shadow.uav, nothing);
    if (span)
        context->ClearUnorderedAccessViewFloat(m_smoke.write, nothing);
    // A texel of m_dense is two cells wide.
    const smoke::Map map(on_map ? covered : smoke::Range{{}, {}}, finest * 2, side);
    for (const smoke::Caster& it : m_casters)
    {
        const Volume& volume = *m_volumes[it.volume];
        const float shown = volume.fade * smoke::share_of(it.size, least);
        if (on_map && it.on_map)
        {
            fill(cmd_list, volume);
            const Irect rect = map.rect(it.range);
            m_shade->run(cmd_list, {u32(rect.width() + 7) / 8, u32(rect.height() + 7) / 8, 1}, {m_dense.read}, {m_shadow.uav}, [&] {
                tell(cmd_list, volume, shown);
                cmd_list.set_c("da_shade_rect", float(rect.lt.x), float(rect.lt.y), float(rect.width()), float(rect.height()));
                cmd_list.set_c("da_shade_corner", with(space.from(map.corner), 0));
                cmd_list.set_c("da_shade_right", with(Fvector().mul(space.right, map.texel), 0));
                cmd_list.set_c("da_shade_up", with(Fvector().mul(space.up, map.texel), 0));
                cmd_list.set_c("da_shade_along", with(space.along, 0));
            });
        }
        if (!span)
            continue;
        const auto [nearest, farthest] = volume.depths(Device.mView);
        const smoke::Air::Part part =
            smoke::Air::part(volume.rect(Device.mFullTransform, width, height), nearest, farthest, span->range.x, span->range.y);
        if (!part.groups[0])
            continue;
        fill(cmd_list, volume);
        m_air->run(cmd_list, part.groups, {m_dense.read}, {m_smoke.write}, [&] {
            tell(cmd_list, volume, shown);
            cmd_list.set_c("da_froxel_grid", float(width), float(height), float(smoke::Air::slices), 0.f);
            cmd_list.set_c("da_froxel_range", span->range);
            cmd_list.set_c("da_froxel_ray", span->ray);
            cmd_list.set_c("m_froxel_v2w", Device.mInvView);
            cmd_list.set_c("da_smoke_box", float(part.first[0]), float(part.first[1]), float(part.first[2]), 0.f);
        });
    }
    last_cast = {Device.dwFrame, on_map ? map.matrix(space) : smoke::nowhere(), span.has_value()};
}

// What da_effect_volume.h and da_effect_volume_cells.h ask for; `shown`: how much there is of the volume.
void EffectVolumes::tell(CBackend& cmd_list, const Volume& volume, const float shown) const
{
    const auto edge = [](const Fvector& of, const u32 cells) { return with(of, float(cells)); };
    const auto into = [&](const Fvector& of, const u32 cells) {
        const Fvector way = Fvector().mul(of, float(cells) / std::max(of.square_magnitude(), 1e-12f));
        return with(way, -way.dotproduct(volume.box.corner));
    };
    cmd_list.set_c("da_volume_corner", with(volume.box.corner, shown));
    cmd_list.set_c("da_volume_x", edge(volume.box.x, volume.cells[0]));
    cmd_list.set_c("da_volume_y", edge(volume.box.y, volume.cells[1]));
    cmd_list.set_c("da_volume_z", edge(volume.box.z, volume.cells[2]));
    cmd_list.set_c("da_volume_in_x", into(volume.box.x, volume.cells[0]));
    cmd_list.set_c("da_volume_in_y", into(volume.box.y, volume.cells[1]));
    cmd_list.set_c("da_volume_in_z", into(volume.box.z, volume.cells[2]));
    cmd_list.set_c("da_volume_texel", 1.f / float(m_size[0]), 1.f / float(m_size[1]), 1.f / float(m_size[2]), volume.metres());
    cmd_list.set_c("da_volume_view", da_pos_decompress(volume.in_hand ? HandsView::fov() : Device.fFOV));
    cmd_list.set_c("da_volume_media", volume.media);
    cmd_list.set_c("da_volume_detail", volume.detail);
    cmd_list.set_c("da_volume_absorb", volume.absorb);
    cmd_list.set_c("da_volume_glows", 1.f / float(m_glows_size[0]), 1.f / float(m_glows_size[1]), 1.f / float(m_glows_size[2]), volume.crisp);
    cmd_list.set_c("da_volume_records", float(volume.records), float(volume.bricks[0]), float(volume.bricks[0] * volume.bricks[1]), 0.f);
}

// The cells become textures once a frame: a volume that has cast and is the next to be drawn finds its own there.
void EffectVolumes::fill(CBackend& cmd_list, const Volume& volume)
{
    if (m_held == &volume)
        return;
    m_held = &volume;
    m_fill->run(cmd_list, volume.bricks, {volume.on_card ? m_card->Records().read : m_fields.srv}, {m_dense.write, m_filled.write},
        [&] { tell(cmd_list, volume, volume.fade); });
}

void EffectVolumes::draw(CBackend& cmd_list, const Volume& volume)
{
    const u32 width = Device.dwRenderWidth, height = Device.dwRenderHeight;
    const Irect rect = volume.rect(cmd_list.xforms.m_vp, width, height);
    // As many rays as pixels while it is small in the picture, one for four when it is not.
    const u32 quality = quality_of_effects(), small = g_volume_look->all_rays_below[quality];
    const u32 finest = small ? 1 : 2;
    if (!m_is_ready || rect.width() <= 0 || rect.height() <= 0 ||
        !reserve_picture((width + finest - 1) / finest, (height + finest - 1) / finest))
        return;
    CGpuTimerScope gpu(CGpuTimers::EffectVolumes);
    const u32 side = u32(rect.width() * rect.height()) <= small ? 1 : 2;

    const float frame = std::fmod(float(da_dither_frame()) * 0.61803399f, 1.f);
    const auto constants = [&] {
        tell(cmd_list, volume, volume.fade);
        cmd_list.set_c("da_volume_step", g_volume_look->ray_step[quality], float(side), float(width), float(height));
        cmd_list.set_c("da_volume_frame", frame, 0.f, 0.f, 0.f);
    };
    gvk::ShaderResourceView* const records = volume.on_card ? m_card->Records().read : m_fields.srv;
    const auto& bricks = volume.bricks;
    fill(cmd_list, volume);
    m_light->run(cmd_list, {(bricks[0] + 1) / 2, (bricks[1] + 1) / 2, (bricks[2] + 1) / 2}, {m_dense.read, m_filled.read}, {m_lit.write}, constants);
    m_mix->run(cmd_list, bricks, {records, m_lit.read}, {m_mixed.write, m_glows.write, m_walls.write}, constants);

    // A pixel more on each side for those the picture mixes.
    const auto small_of = [&](const int at, const int size, const int more) { return std::clamp(at / int(side) + more, 0, (size + int(side) - 1) / int(side)); };
    const Irect rays = Irect{}.set(small_of(rect.lt.x, int(width), -2), small_of(rect.lt.y, int(height), -2), small_of(rect.rb.x, int(width), 3), small_of(rect.rb.y, int(height), 3));
    m_march->run(cmd_list, {u32(rays.width() + 7) / 8, u32(rays.height() + 7) / 8, 1}, {m_mixed.read, m_filled.read, m_dense.read, m_glows.read, m_walls.read}, {m_rays.write, m_depths.write}, [&] {
        constants();
        cmd_list.set_c("da_volume_rect", float(rays.lt.x), float(rays.lt.y), float(rays.width()), float(rays.height()));
    });

    SceneTargets& targets = *RImplementation.Target;
    targets.u_setrt(cmd_list, targets.rt_Generic_0, nullptr, nullptr, targets.rt_Render_Depth);
    cmd_list.set_Element(m_paper->E[0]);
    constants();
    cmd_list.set_c("da_volume_quad", float(rect.lt.x) / float(width) * 2 - 1, 1 - float(rect.lt.y) / float(height) * 2, float(rect.rb.x) / float(width) * 2 - 1,
        1 - float(rect.rb.y) / float(height) * 2);
    gvk::ShaderResourceView* const read[]{m_rays.read, m_depths.read, m_mixed.read}, *const none[]{nullptr, nullptr, nullptr};
    cmd_list.set_Resources(gvk::Stage::PS, 20, 3, read);
    cmd_list.set_Geometry(m_quad._get());
    cmd_list.set_CullMode(CULL_NONE);
    cmd_list.Render(gvk::PT_TRIANGLELIST, 0, 0, 4, 0, 2);
    cmd_list.set_CullMode(CULL_CCW);
    cmd_list.set_Resources(gvk::Stage::PS, 20, 3, none);
}

void EffectVolumes::List(R_dsgraph_structure& graph) const
{
    for (u32 i = 0; i < m_volumes_count && graph.o.is_main_pass; ++i)
        if (Volume& it = *m_volumes[i]; (!it.on_card || m_has_card) && (it.in_hand || RImplementation.HOM.visible(it.vis.box)))
            graph.add_part({&it, nullptr, Fidentity}, nullptr);
    for (u32 i = 0; i < m_sheets_count; ++i)
    {
        Sheet& it = *m_sheets[i];
        if (it.on_card && !m_has_card)
            continue;
        u32 planes = graph.o.view_frustum.getMask();
        const ShaderElement* const caster = it.shader->E[SE_R2_SHADOW]._get();
        if (graph.o.is_main_pass ? !it.in_hand && !RImplementation.HOM.visible(it.vis.box) :
                                   it.in_hand || !caster || caster->flags.bStrictB2F || graph.o.view_frustum.testSphere(it.vis.sphere.P, it.vis.sphere.R, planes) == fcvNone)
            continue;
        graph.add_part({&it, nullptr, Fidentity, it.in_hand ? u32(ScenePart::Hands) : 0u}, nullptr);
    }
}
} // namespace xray::render
