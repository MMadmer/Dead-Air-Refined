// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#pragma hdrstop

#include "EffectMeshes.h"
#include "LightTrack.h"
#include "da_autolod.h"

#include "Layers/Vulkan/Core/gvk_commands.h"
#include "Layers/Vulkan/Core/gvk_memory.h"

#include "xrCore/Hitches.h"
#include "xrCore/Tuning.h"
#include "xrCore/_quaternion.h"
#include "xrEngine/IRenderable.h"

#include <bit>
#include <numeric>

namespace xray::render
{
namespace
{
constexpr u32 words_of_instance = sizeof(MeshInstance) / sizeof(u32);
constexpr u32 most_models = 16; // of a renderer

// Those of a size on the screen are drawn together, with the detail that will do for the greatest of them: the first group
// is of any size, the others end at the ones of the table.
constexpr u32 count_of_sizes = 8;
// A pose has the groups of its sizes twice: those in the main view, then the others, who are only shadows.
constexpr u32 groups_of_pose = count_of_sizes * 2;
constexpr float whole_detail = std::numeric_limits<float>::max();

struct MeshGroups
{
    std::array<float, count_of_sizes - 1> sizes;
    // How many poses of a motion they leave out: far away nobody sees them, and fewer groups are drawn faster.
    std::array<u32, count_of_sizes - 1> poses_apart;
    // Nobody looks at one of a crowd alone: it does with the detail of a smaller model, its shadow with even less.
    float detail, shadow_detail, plain_below;
    u32 poses_a_frame;

    void Read(const Tuning::Section& in)
    {
        in(sizes, "sizes");
        in(poses_apart, "poses_apart", 1, 10000);
        in(detail, "detail");
        in(shadow_detail, "shadow_detail");
        in(plain_below, "plain_below");
        in(poses_a_frame, "poses_a_frame", 1);
    }
};
const Tuning::Table<MeshGroups> g_mesh_groups{"engine_effect_meshes"};
} // namespace

class EffectMeshes::Body final : public RenderableBase
{
public:
    explicit Body(CRenderVisual* const model) { renderable.visual = model; }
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
        const float* const cube = sky->get_hemi_cube();
        light[0] = bytes(cube[CROS_impl::CUBE_FACE_POS_X], cube[CROS_impl::CUBE_FACE_POS_Y], cube[CROS_impl::CUBE_FACE_POS_Z], g_surface_light->thing_hemi * sky->get_hemi());
        light[1] = bytes(cube[CROS_impl::CUBE_FACE_NEG_X], cube[CROS_impl::CUBE_FACE_NEG_Y], cube[CROS_impl::CUBE_FACE_NEG_Z], g_surface_light->thing_sun * sky->get_sun());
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
        CRenderVisual* const whole = static_cast<CRenderVisual*>(RImplementation.model_Create(std::string(name).c_str()));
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

MeshCloud* EffectMeshes::next(const MeshPoses::Part& part, const float size, const xr_vector<Fmatrix>* const bones, const SkinPlace& skin,
    const effects::Drawn& of, const Fbox& box, const Fsphere& greatest, Body* const body)
{
    if (m_shown == m_clouds.size())
        m_clouds.push_back({std::make_unique<MeshCloud>()});
    Shown& shown = m_clouds[m_shown];
    MeshCloud& cloud = *shown.cloud;
    if (!cloud.show(*part.visual, part.window(size), bones, skin))
        return nullptr;
    ++m_shown;
    shown.body = body;
    shown.in_hand = of.in_hand;
    shown.in_main = shown.in_others = true;
    cloud.plain = size < g_mesh_groups->plain_below;
    cloud.count = 0;
    cloud.args = nullptr;
    cloud.place = nullptr;
    cloud.vis.fade = {}; // it was another's in the last frame
    cloud.vis.box = box;
    // The shader, its tessellation and the textures are chosen for one of them, not for a thing as great as all together.
    cloud.vis.sphere = greatest;
    return &cloud;
}

void EffectMeshes::take(const effects::Drawn& of, const Models& models, u32& may, Body* const body)
{
    const auto records = m_show->records(effects::Shown::Mesh).subspan(of.first, of.count);
    const auto scale_of = [&](const effects::Record& record) {
        return of.fade * std::max({_abs(record.half(6, 0)), _abs(record.half(6, 1)), _abs(record.half(7, 0))});
    };
    const MeshGroups tuned = *g_mesh_groups;
    // The keys of a model lie behind those of the one before it, by its poses.
    std::array<u32, most_models> begins;
    u32 count = 0;
    for (u32 model = 0; model < models.all.size(); ++model)
    {
        begins[model] = count;
        count += models.all[model]->count() * groups_of_pose;
    }
    m_numbers.assign(count, 0);
    m_groups.clear();
    m_group_of.resize(records.size());
    for (u32 i = 0; i < records.size(); ++i)
    {
        const effects::Record& record = records[i];
        const u32 model = u32(std::clamp(s32(record.cells[14]), 0, s32(models.all.size()) - 1));
        const MeshPoses& poses = *models.all[model];
        const float scale = scale_of(record);
        const Fvector place = record.place();
        const float reach = poses.reach() * scale;
        const bool in_view = of.in_hand || RImplementation.ViewBase.testSphere_dirty(place, reach);
        const float size = of.in_hand ? whole_detail : da_autolod_size(reach, Device.vCameraPosition.distance_to(place));
        u32 step = count_of_sizes - 1;
        while (step && size > tuned.sizes[step - 1])
            --step;
        const u32 key = begins[model] + poses.at(record.half(13, 1), record.number(15), step ? tuned.poses_apart[step - 1] : 1) * groups_of_pose + step + (in_view ? 0 : count_of_sizes);
        u32& number = m_numbers[key];
        if (!number)
        {
            m_groups.push_back({.key = key, .places = Fbox().invalidate()});
            number = u32(m_groups.size());
        }
        Group& group = m_groups[m_group_of[i] = number - 1];
        ++group.count;
        group.largest = std::max(group.largest, scale);
        if (size > group.size)
        {
            group.size = size;
            group.greatest = {place, reach};
        }
        group.places.modify(place);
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

    m_by_key.resize(m_groups.size());
    std::iota(m_by_key.begin(), m_by_key.end(), 0);
    std::ranges::sort(m_by_key, {}, [&](const u32 group) { return m_groups[group].key; });
    u32 model = 0, stood = u32(-1);
    const xr_vector<Fmatrix>* bones = nullptr;
    for (const u32 number : m_by_key)
    {
        const Group& group = m_groups[number];
        while (model + 1 < models.all.size() && group.key >= begins[model + 1])
            ++model;
        MeshPoses& poses = *models.all[model];
        const std::span<const MeshPoses::Part> parts = poses.parts();
        if (const u32 stands = group.key / groups_of_pose; stands != std::exchange(stood, stands))
        {
            bones = poses.bones((group.key - begins[model]) / groups_of_pose, may);
            m_stands.assign(parts.size(), {});
            if (bones)
                std::ranges::transform(parts, m_stands.begin(), [pose = skinning_pose(*bones)](const MeshPoses::Part& part) { return part.stand(pose); });
        }
        Fbox around = group.places;
        around.grow(models.reach * group.largest);
        const auto show = [&](const float size, const bool in_main, const bool in_others) {
            for (size_t part = 0; part < parts.size(); ++part)
            {
                MeshCloud* const cloud = next(parts[part], size, bones, m_stands[part], of, around, group.greatest, body);
                if (!cloud)
                    continue;
                m_clouds[m_shown - 1].in_main = in_main;
                m_clouds[m_shown - 1].in_others = in_others;
                cloud->count = group.count;
                cloud->instances.address = u64(group.first) * sizeof(MeshInstance); // the buffer's comes to it
                cloud->place = [this, from = group.first, fade = of.fade](const u32 one) {
                    return place_of(m_show->records(effects::Shown::Mesh)[m_order[from + one]], fade);
                };
            }
        };
        if (group.key % groups_of_pose < count_of_sizes)
            show(of.in_hand ? whole_detail : group.size * tuned.detail, true, false);
        if (!of.in_hand)
            show(group.size * tuned.shadow_detail, false, true);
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
    u32 on_card = 0, may = g_mesh_groups->poses_a_frame;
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
        const float reach = models.reach * of.renderer->settings.number("largest", 1);
        const Fsphere nearest{Fvector(Device.vCameraPosition).max(box.vMin).min(box.vMax), reach};
        box.grow(reach);
        const u32 room = show.sight().drawings[of.drawing].room, number = u32(m_card_drawings.size());
        m_card_drawings.push_back({of.drawing, u32(models.all.size()), on_card});
        for (u32 model = 0; model < models.all.size(); ++model, on_card += room)
        {
            const xr_vector<Fmatrix>* const bones = models.all[model]->bones(0, may);
            const u32 pose = bones ? skinning_pose(*bones) : 0;
            for (const MeshPoses::Part& part : models.all[model]->parts())
            {
                MeshCloud* const cloud = next(part, whole_detail, bones, bones ? part.stand(pose) : SkinPlace{}, of, box, nearest, lit.body.get());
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
        const auto& [cloud, body, in_hand, in_main, in_others] = m_clouds[i];
        if (graph.o.is_main_pass)
        {
            if (!in_main || (!in_hand && !RImplementation.HOM.visible(cloud->vis.box)))
                continue;
        }
        else
        {
            u32 planes = graph.o.view_frustum.getMask();
            if (!in_others || in_hand || graph.o.view_frustum.testAABB(cloud->vis.box.data(), planes) == fcvNone)
                continue;
        }
        graph.add_part({cloud.get(), nullptr, Fidentity, in_hand ? u32(ScenePart::Hands) : 0u}, body);
    }
}
} // namespace xray::render
