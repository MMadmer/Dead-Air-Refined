// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "EffectMeshes.h"
#include "LightTrack.h"

#include "Layers/Vulkan/Core/gvk_commands.h"
#include "Layers/Vulkan/Core/gvk_memory.h"

#include "xrCore/Hitches.h"
#include "xrCore/_quaternion.h"
#include "xrEngine/IRenderable.h"

#include <bit>

namespace xray::render
{
namespace
{
constexpr u32 words_of_instance = sizeof(MeshInstance) / sizeof(u32);
constexpr u32 most_models = 16; // of a renderer

// How much of the detail those of a group are drawn with, and how many poses of a second they leave out: far away nobody
// sees them, and fewer groups are drawn faster.
constexpr struct
{
    float share;
    u32 apart; // poses
} details[]{{1, 1}, {0.5f, 2}, {0, 6}};
constexpr u32 most_details = u32(std::size(details));
constexpr u32 poses_a_frame = 16; // to work out
} // namespace

class EffectMeshes::Body final : public RenderableBase
{
public:
    explicit Body(dxRender_Visual* const model) { renderable.visual = model; }
    ~Body() override { renderable.visual = nullptr; }
    void renderable_Parts(SceneParts&) override {}

    void tell_light(const Fvector& place, u32 (&light)[3])
    {
        renderable.xform.translate(place);
        CROS_impl* const sky = static_cast<CROS_impl*>(renderable_ROS());
        if (!sky)
            return;
        sky->update_smooth(this);
        const auto bytes = [](const float a, const float b, const float c, const float d) {
            const auto byte = [](const float share) { return u32(std::clamp(share, 0.f, 1.f) * 255.f + 0.5f); };
            return byte(a) | byte(b) << 8 | byte(c) << 16 | byte(d) << 24;
        };
        // The shares of CRender::apply_object.
        const float* const cube = sky->get_hemi_cube();
        light[0] = bytes(cube[CROS_impl::CUBE_FACE_POS_X], cube[CROS_impl::CUBE_FACE_POS_Y], cube[CROS_impl::CUBE_FACE_POS_Z], 0.75f * sky->get_hemi());
        light[1] = bytes(cube[CROS_impl::CUBE_FACE_NEG_X], cube[CROS_impl::CUBE_FACE_NEG_Y], cube[CROS_impl::CUBE_FACE_NEG_Z], 0.75f * sky->get_sun());
        light[2] = bytes(sky->get_wet(), 0, 0, 0);
    }
};

EffectMeshes::EffectMeshes() = default;
EffectMeshes::~EffectMeshes() { Destroy(); }

bool EffectMeshes::Create() { return m_pass.create("da_effect_meshes", {}); }

void EffectMeshes::Destroy()
{
    m_clouds.clear();
    m_shown = 0;
    m_lit.clear();
    m_card_drawings.clear();
    m_instances = 0;
    m_models.clear();
    m_draws_buffer.destroy();
    m_records.destroy();
    m_order_buffer.destroy();
    m_made.drop();
    m_pass.destroy();
}

// `models` names the models, one after another with commas between them, `motions` what they do.
const EffectMeshes::Models& EffectMeshes::models_of(const effects::Drawn& drawn)
{
    Models& it = m_models[drawn.renderer];
    if (!it.of.expired())
        return it;
    const Hitches::Scope work(Hitches::Work::Particles, drawn.effect->name.c_str());
    it = {.of = drawn.effect->weak_from_this()};
    std::string_view names = drawn.renderer->settings.text("models");
    while (!names.empty() && it.all.size() < most_models)
    {
        const size_t comma = names.find(',');
        std::string_view name = names.substr(0, comma);
        names.remove_prefix(comma == names.npos ? names.size() : comma + 1);
        while (!name.empty() && name.front() == ' ')
            name.remove_prefix(1);
        while (!name.empty() && name.back() == ' ')
            name.remove_suffix(1);
        if (name.empty())
            continue;
        dxRender_Visual* const whole = static_cast<dxRender_Visual*>(RImplementation.model_Create(std::string(name).c_str()));
        if (!whole)
            continue;
        it.reach = std::max(it.reach, it.all.emplace_back(std::make_unique<MeshPoses>(whole, name, drawn.renderer->settings.text("motions")))->reach());
    }
    if (it.all.empty())
        Msg("! [effects] %s: a mesh renderer of '%s' names no model", drawn.effect->name.c_str(), drawn.emitter->name.c_str());
    return it;
}

// rows_of of da_mesh_instance.h.
Fmatrix EffectMeshes::place_of(const effects::Record& record, const float fade)
{
    Fquaternion q;
    q.set(record.half(5, 1), record.half(4, 0), record.half(4, 1), record.half(5, 0)).normalize();
    const auto axis = [](const float x, const float y, const float z, const float size) { return Fvector{x * size, y * size, z * size}; };
    Fmatrix place = Fidentity;
    place.i = axis(1 - 2 * (q.y * q.y + q.z * q.z), 2 * (q.x * q.y + q.w * q.z), 2 * (q.x * q.z - q.w * q.y), record.half(6, 0) * fade);
    place.j = axis(2 * (q.x * q.y - q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z + q.w * q.x), record.half(6, 1) * fade);
    place.k = axis(2 * (q.x * q.z + q.w * q.y), 2 * (q.y * q.z - q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y), record.half(7, 0) * fade);
    place.c = record.place();
    return place;
}

MeshCloud* EffectMeshes::next(dxRender_Visual& part, const float detail, const xr_vector<Fmatrix>* const bones, const u32 pose,
    const effects::Drawn& of, const Fbox& box, Body* const body)
{
    if (m_shown == m_clouds.size())
        m_clouds.push_back({std::make_unique<MeshCloud>()});
    Shown& shown = m_clouds[m_shown];
    MeshCloud& cloud = *shown.cloud;
    if (!cloud.show(part, detail, bones, pose))
        return nullptr;
    ++m_shown;
    shown.body = body;
    shown.in_hand = of.in_hand;
    cloud.count = 0;
    cloud.args = nullptr;
    cloud.place = nullptr;
    cloud.vis.fade = {}; // it was another's in the last frame
    cloud.vis.box = box;
    cloud.vis.box.getsphere(cloud.vis.sphere.P, cloud.vis.sphere.R);
    return &cloud;
}

void EffectMeshes::take(const effects::Drawn& of, const Models& models, u32& may, Body* const body)
{
    const auto records = m_show->records(effects::Shown::Mesh).subspan(of.first, of.count);
    const auto scale_of = [&](const effects::Record& record) {
        return of.fade * std::max({_abs(record.half(6, 0)), _abs(record.half(6, 1)), _abs(record.half(7, 0))});
    };
    // The groups of a model lie behind those of the one before it: by its poses, then by the detail.
    std::array<u32, most_models> begins;
    u32 count = 0;
    for (u32 model = 0; model < models.all.size(); ++model)
    {
        begins[model] = count;
        count += models.all[model]->count() * most_details;
    }
    m_groups.assign(count, {});
    m_group_of.resize(records.size());
    for (u32 i = 0; i < records.size(); ++i)
    {
        const effects::Record& record = records[i];
        const u32 model = u32(std::clamp(s32(record.cells[14]), 0, s32(models.all.size()) - 1));
        const MeshPoses& poses = *models.all[model];
        const float scale = scale_of(record);
        const float lod = of.in_hand ? 1.f : calcLOD(poses.reach() * scale / (Device.vCameraPosition.distance_to_sqr(record.place()) + EPS));
        const u32 detail = std::min(u32((1 - lod) * float(most_details)), most_details - 1);
        Group& group = m_groups[m_group_of[i] = begins[model] + poses.at(record.half(13, 1), record.number(15), details[detail].apart) * most_details + detail];
        ++group.count;
        group.largest = std::max(group.largest, scale);
    }
    u32 first = u32(m_order.size());
    m_order.resize(first + records.size());
    for (Group& group : m_groups)
    {
        group.first = first;
        first += std::exchange(group.count, 0);
    }
    for (u32 i = 0; i < records.size(); ++i)
    {
        Group& group = m_groups[m_group_of[i]];
        m_order[group.first + group.count++] = of.first + i;
    }

    for (u32 model = 0; model < models.all.size(); ++model)
    {
        MeshPoses& poses = *models.all[model];
        for (u32 i = 0; i < poses.count() * most_details; ++i)
        {
            const Group& group = m_groups[begins[model] + i];
            if (!group.count)
                continue;
            Fbox around;
            around.set(of.bounds.least, of.bounds.greatest);
            around.grow(models.reach * group.largest);
            const xr_vector<Fmatrix>* const bones = poses.bones(i / most_details, may);
            const u32 pose = bones ? skinning_pose(*bones) : 0;
            for (dxRender_Visual* const part : poses.parts())
            {
                MeshCloud* const cloud = next(*part, details[i % most_details].share, bones, pose, of, around, body);
                if (!cloud)
                    continue;
                cloud->count = group.count;
                cloud->instances.address = u64(group.first) * sizeof(MeshInstance); // the buffer's comes to it
                cloud->place = [this, from = group.first, fade = of.fade](const u32 one) {
                    return place_of(m_show->records(effects::Shown::Mesh)[m_order[from + one]], fade);
                };
            }
        }
    }
}

void EffectMeshes::Take(const effects::Show& show, EffectCard* const card, const float dt)
{
    m_show = &show;
    m_shown = m_instances = 0;
    m_order.clear();
    m_card_drawings.clear();
    m_card_parts.clear();
    std::erase_if(m_models, [](const auto& known) { return known.second.of.expired(); });
    for (auto& [key, lit] : m_lit)
        lit.shown = false;

    const auto drawn = show.drawn(effects::Shown::Mesh);
    m_draws.assign(drawn.size(), {});
    u32 on_card = 0, may = poses_a_frame;
    for (u32 i = 0; i < drawn.size(); ++i)
    {
        const effects::Drawn& of = drawn[i];
        const bool is_on_card = of.drawing != effects::no_slot;
        if (is_on_card ? !card : !of.count)
            continue;
        const Models& models = models_of(of);
        if (models.all.empty())
            continue;

        Lit& lit = m_lit[{of.handle.index, of.handle.generation, of.renderer}];
        if (!lit.body)
            lit.body = std::make_unique<Body>(models.all[0]->whole());
        lit.shown = true;
        Draw& draw = m_draws[i];
        draw = {{}, of.fade, dt, u32(models.all.size())};
        lit.body->tell_light(Fvector().add(of.bounds.least, of.bounds.greatest).mul(0.5f), draw.light);

        if (!is_on_card)
        {
            take(of, models, may, lit.body.get());
            continue;
        }
        // Nobody knows here how many there are, nor what they do: one pose for all of them.
        Fbox box;
        box.set(of.bounds.least, of.bounds.greatest);
        box.grow(models.reach * of.renderer->settings.number("largest", 1));
        const u32 room = show.sight().drawings[of.drawing].room, number = u32(m_card_drawings.size());
        m_card_drawings.push_back({of.drawing, u32(models.all.size()), on_card});
        for (u32 model = 0; model < models.all.size(); ++model, on_card += room)
        {
            const xr_vector<Fmatrix>* const bones = models.all[model]->bones(0, may);
            const u32 pose = bones ? skinning_pose(*bones) : 0;
            for (dxRender_Visual* const part : models.all[model]->parts())
            {
                MeshCloud* const cloud = next(*part, 1, bones, pose, of, box, lit.body.get());
                if (!cloud)
                    continue;
                cloud->instances.address = u64(on_card) * sizeof(MeshInstance);
                cloud->args_offset = u32(m_card_parts.size()) * EffectCard::args_bytes;
                m_card_parts.push_back({number, model, cloud->window().primitive_count * 3, cloud->window().start_index, cloud->window().base_vertex});
            }
        }
    }
    m_instances = u32(m_order.size());
    std::erase_if(m_lit, [](const auto& known) { return !known.second.shown; });

    // The buffer of the instances grows here: the drawing threads only read it.
    if (!m_shown)
        return;
    gvk::Context* const context = HW.get_context(CHW::IMM_CTX_ID);
    const auto room = [](da_snow_gpu::Buffer& buffer, const size_t count, const u32 stride) {
        return count <= buffer.capacity || buffer.reserve(std::bit_ceil(u32(count)), stride, false);
    };
    m_records_count = m_order.empty() ? 0 : *std::ranges::max_element(m_order) + 1;
    if (!m_made.reserve(context, (m_instances + on_card) * words_of_instance) || !room(m_draws_buffer, m_draws.size(), sizeof(Draw)) ||
        !room(m_records, m_records_count, sizeof(effects::Record)) || !room(m_order_buffer, m_order.size(), sizeof(u32)) ||
        (card && !card->ReserveMeshDraws(context, u32(m_card_parts.size()))))
    {
        m_shown = m_instances = 0;
        m_card_drawings.clear();
        return;
    }
    const u64 address = gvk::BufferAddress(m_made.buffer);
    for (u32 i = 0; i < m_shown; ++i)
    {
        MeshCloud& cloud = *m_clouds[i].cloud;
        const bool is_on_card = !cloud.count;
        if (is_on_card)
            cloud.args = card->MeshArguments();
        cloud.instances = {address + cloud.instances.address + (is_on_card ? u64(m_instances) * sizeof(MeshInstance) : 0), sizeof(MeshInstance)};
    }
}

void EffectMeshes::Expand(CBackend& cmd_list)
{
    if (!m_shown)
        return;
    m_draws_buffer.upload(cmd_list, m_draws.data(), u32(m_draws.size()));
    if (m_instances)
    {
        m_records.upload(cmd_list, m_show->records(effects::Shown::Mesh).data(), m_records_count);
        m_order_buffer.upload(cmd_list, m_order.data(), m_instances);
        da_snow_gpu::dispatch(cmd_list, m_pass, (m_instances + 63) / 64, 1, 1, {{0, m_draws_buffer.srv}, {1, m_records.srv}, {2, m_order_buffer.srv}},
            {m_made.write}, [&] { cmd_list.set_c("da_effect_records", float(m_instances), 0.f, 0.f, 0.f); });
    }
    gvk::Resource* const made = m_made.buffer;
    gvk::RequireRead(HW.get_context(cmd_list.context_id), &made, 1);
}

bool EffectMeshes::ExpandCard(CBackend& cmd_list, EffectCard& card) const
{
    if (m_card_drawings.empty())
        return true;
    gvk::Context* const context = HW.get_context(cmd_list.context_id);
    const bool done = card.ExpandMeshes(context, m_show->sight(), m_card_drawings, m_card_parts, m_draws_buffer.srv, m_made.write, m_instances);
    gvk::Resource* const made = m_made.buffer;
    gvk::RequireRead(context, &made, 1);
    return done;
}

void EffectMeshes::List(R_dsgraph_structure& graph) const
{
    for (u32 i = 0; i < m_shown; ++i)
    {
        const auto& [cloud, body, in_hand] = m_clouds[i];
        if (graph.o.is_main_pass)
        {
            if (!in_hand && !RImplementation.HOM.visible(cloud->vis.box))
                continue;
        }
        else
        {
            u32 planes = graph.o.view_frustum.getMask();
            if (in_hand || graph.o.view_frustum.testSphere(cloud->vis.sphere.P, cloud->vis.sphere.R, planes) == fcvNone)
                continue;
        }
        graph.add_part({cloud.get(), nullptr, Fidentity, in_hand ? u32(ScenePart::Hands) : 0u}, body);
    }
}
} // namespace xray::render
