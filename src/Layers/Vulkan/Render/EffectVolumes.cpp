// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "EffectVolumes.h"
#include "da_temporal.h"

#include "Layers/Vulkan/Backend/GpuTimers.h"
#include "xrEngine/EffectStage.h"

#include <bit>
#include <cmath>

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
} // namespace

class EffectVolumes::Pass final : public IBlender
{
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
            c.r_dx11Texture(name, texture);
        for (const pcstr sampler : {"smp_nofilter", "smp_rtlinear", "smp_linear"})
            c.r_dx11Sampler(sampler);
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
        std::array<gvk::UnorderedAccessView*, 2> bound{};
        std::ranges::copy(writes, bound.begin());
        constexpr u32 kept[]{~0u, ~0u};
        gvk::Context* const context = HW.get_context(cmd_list.context_id);
        context->CSSetUnorderedAccessViews(0, u32(writes.size()), bound.data(), kept);
        cmd_list.Compute(groups[0], groups[1], groups[2]);
        bound.fill(nullptr);
        context->CSSetUnorderedAccessViews(0, u32(writes.size()), bound.data(), kept);
        for (slot = 0; slot < reads.size(); ++slot)
            cmd_list.set_Resource(gvk::Stage::CS, slot, nullptr);
    }
};

class EffectVolumes::Volume final : public dxRender_Visual
{
public:
    EffectVolumes* owner = nullptr;
    effects::GridBox box{};
    std::array<u32, 3> cells{}, bricks{};
    bool on_card = false;
    u32 records = 0; // where they begin
    float fade = 1;
    float crisp = 0;
    Fvector4 media{}, detail{}, absorb{};

    Volume() { Type = MT_PARTICLE_EFFECT; }
    void Render(CBackend& cmd_list, float, bool) override { owner->draw(cmd_list, *this); }

    // The part of the picture it is in; all of it when the camera is among its corners.
    Irect rect(const Fmatrix& to_clip, const u32 width, const u32 height) const
    {
        Fvector2 least{flt_max, flt_max}, greatest{-flt_max, -flt_max};
        for (u32 corner = 0; corner < 8; ++corner)
        {
            Fvector p = box.corner;
            for (const auto& [bit, edge] : {std::pair{1u, &box.x}, {2u, &box.y}, {4u, &box.z}})
                if (corner & bit)
                    p.add(*edge);
            Fvector4 clip;
            to_clip.transform(clip, p);
            if (clip.w < 0.05f)
                return Irect{}.set(0, 0, int(width), int(height));
            // transform() has divided by w.
            least.min(Fvector2{clip.x, clip.y});
            greatest.max(Fvector2{clip.x, clip.y});
        }
        const auto pixel = [](const float of_one, const u32 size) { return std::clamp(of_one, 0.f, 1.f) * float(size); };
        return Irect{}.set(int(pixel(least.x * 0.5f + 0.5f, width)), int(pixel(0.5f - greatest.y * 0.5f, height)),
            int(std::ceil(pixel(greatest.x * 0.5f + 0.5f, width))), int(std::ceil(pixel(0.5f - least.y * 0.5f, height))));
    }
};

class EffectVolumes::Sheet final : public dxRender_Visual
{
public:
    const EffectVolumes* owner = nullptr;
    std::array<u32, 2> cells{};
    u32 bricks = 0;
    bool on_card = false;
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
    const std::vector<std::pair<pcstr, pcstr>> light{{"s_froxel_cur", "$user$da_froxel_cur"}, {"s_tonemap", r2_RT_luminance_cur}, {"env_s0", r2_T_envs0},
        {"env_s1", r2_T_envs1}, {"s_da_lights", "$user$da_lights"}, {"s_da_light_grid", "$user$da_light_grid"}};
    const auto make = [](std::unique_ptr<Pass>& pass, const pcstr name, const std::vector<std::pair<pcstr, pcstr>>& textures) {
        pass = std::make_unique<Pass>(name, textures);
        return pass->make();
    };
    const bool made = make(m_fill, "da_effect_volume_fill", {}) && make(m_light, "da_effect_volume_light", light) && make(m_mix, "da_effect_volume_mix", {}) &&
        make(m_march, "da_effect_volume_march", {{"s_position", r2_RT_P}, {"s_cloud_detail", "da\\da_cloud_detail"}}) && make(m_weave, "da_effect_sheet", {});
    if (made)
    {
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
    for (Cells* const cells : {&m_dense, &m_filled, &m_lit, &m_mixed, &m_glows})
        cells->drop();
    m_rays.drop();
    m_depths.drop();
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
    const bool made = create(m_mixed, wanted, gvk::FORMAT_R16G16B16A16_FLOAT) && create(m_dense, part(2), gvk::FORMAT_R16_FLOAT) &&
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
    m_has_card = m_is_ready = false;
    m_volumes_count = m_sheets_count = 0;
    m_field_records = m_sheet_records = 0;
    if (!m_weave)
        return;
    const auto next = []<typename Of>(std::vector<std::unique_ptr<Of>>& all, u32& count) -> Of& {
        if (count == all.size())
            all.push_back(std::make_unique<Of>());
        return *all[count++];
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
        it.records = *records;
        it.fade = std::min(of.fade, 1.f);
        const float tile = std::max(settings.number("detail_size", 0.3f), 0.01f);
        it.media = {std::clamp(settings.number("lobe", 0.5f), -0.95f, 0.95f), std::max(settings.number("surface", 0), 0.f),
            std::max(settings.number("edges", 3), 0.f), std::max(settings.number("brightest", 0), 0.f)};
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

void EffectVolumes::draw(CBackend& cmd_list, const Volume& volume)
{
    const u32 width = Device.dwRenderWidth, height = Device.dwRenderHeight;
    const Irect rect = volume.rect(cmd_list.xforms.m_vp, width, height);
    if (!m_is_ready || rect.width() <= 0 || rect.height() <= 0 || !reserve_picture(width, height))
        return;
    CGpuTimerScope gpu(CGpuTimers::EffectVolumes);
    // As many rays as pixels while it is small in the picture, one for four when it is not.
    constexpr u32 small[]{0, 60'000, 150'000, 350'000};
    constexpr float strides[]{1.6f, 1.25f, 1.f, 0.8f};
    const u32 quality = u32(std::clamp(ps_effects_quality, 0, 3));
    const u32 side = u32(rect.width() * rect.height()) <= small[quality] ? 1 : 2;

    const auto edge = [](const Fvector& of, const u32 cells) { return with(of, float(cells)); };
    const auto into = [&](const Fvector& of, const u32 cells) {
        const Fvector way = Fvector().mul(of, float(cells) / std::max(of.square_magnitude(), 1e-12f));
        return with(way, -way.dotproduct(volume.box.corner));
    };
    const float frame = std::fmod(float(da_dither_frame()) * 0.61803399f, 1.f), metres = volume.box.x.magnitude() / float(volume.cells[0]);
    const auto constants = [&] {
        cmd_list.set_c("da_volume_corner", with(volume.box.corner, volume.fade));
        cmd_list.set_c("da_volume_x", edge(volume.box.x, volume.cells[0]));
        cmd_list.set_c("da_volume_y", edge(volume.box.y, volume.cells[1]));
        cmd_list.set_c("da_volume_z", edge(volume.box.z, volume.cells[2]));
        cmd_list.set_c("da_volume_in_x", into(volume.box.x, volume.cells[0]));
        cmd_list.set_c("da_volume_in_y", into(volume.box.y, volume.cells[1]));
        cmd_list.set_c("da_volume_in_z", into(volume.box.z, volume.cells[2]));
        cmd_list.set_c("da_volume_texel", 1.f / float(m_size[0]), 1.f / float(m_size[1]), 1.f / float(m_size[2]), metres);
        cmd_list.set_c("da_volume_media", volume.media);
        cmd_list.set_c("da_volume_detail", volume.detail);
        cmd_list.set_c("da_volume_absorb", volume.absorb);
        cmd_list.set_c("da_volume_step", strides[quality], float(side), float(width), float(height));
        cmd_list.set_c("da_volume_records", float(volume.records), float(volume.bricks[0]), float(volume.bricks[0] * volume.bricks[1]), 0.f);
        cmd_list.set_c("da_volume_frame", frame, 0.f, 0.f, 0.f);
        cmd_list.set_c("da_volume_glows", 1.f / float(m_glows_size[0]), 1.f / float(m_glows_size[1]), 1.f / float(m_glows_size[2]), volume.crisp);
    };
    gvk::ShaderResourceView* const records = volume.on_card ? m_card->Records().read : m_fields.srv;
    const auto& bricks = volume.bricks;
    m_fill->run(cmd_list, bricks, {records}, {m_dense.write, m_filled.write}, constants);
    m_light->run(cmd_list, {(bricks[0] + 1) / 2, (bricks[1] + 1) / 2, (bricks[2] + 1) / 2}, {m_dense.read, m_filled.read}, {m_lit.write}, constants);
    m_mix->run(cmd_list, bricks, {records, m_lit.read}, {m_mixed.write, m_glows.write}, constants);

    // A pixel more on each side for those the picture mixes.
    const auto small_of = [&](const int at, const int size, const int more) { return std::clamp(at / int(side) + more, 0, (size + int(side) - 1) / int(side)); };
    const Irect rays = Irect{}.set(small_of(rect.lt.x, int(width), -2), small_of(rect.lt.y, int(height), -2), small_of(rect.rb.x, int(width), 3), small_of(rect.rb.y, int(height), 3));
    m_march->run(cmd_list, {u32(rays.width() + 7) / 8, u32(rays.height() + 7) / 8, 1}, {m_mixed.read, m_filled.read, m_dense.read, m_glows.read}, {m_rays.write, m_depths.write}, [&] {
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
        if (Volume& it = *m_volumes[i]; (!it.on_card || m_has_card) && RImplementation.HOM.visible(it.vis.box))
            graph.add_part({&it, nullptr, Fidentity}, nullptr);
    for (u32 i = 0; i < m_sheets_count; ++i)
    {
        Sheet& it = *m_sheets[i];
        if (it.on_card && !m_has_card)
            continue;
        u32 planes = graph.o.view_frustum.getMask();
        const ShaderElement* const caster = it.shader->E[SE_R2_SHADOW]._get();
        if (graph.o.is_main_pass ? !RImplementation.HOM.visible(it.vis.box) :
                                   !caster || caster->flags.bStrictB2F || graph.o.view_frustum.testSphere(it.vis.sphere.P, it.vis.sphere.R, planes) == fcvNone)
            continue;
        graph.add_part({&it, nullptr, Fidentity}, nullptr);
    }
}
} // namespace xray::render
