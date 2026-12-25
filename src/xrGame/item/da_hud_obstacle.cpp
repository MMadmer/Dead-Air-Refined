// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "item/da_hud_obstacle.h"

#include "item/player_hud.h"
#include "object/Level.h"
#include "level/GamePersistent.h"
#include "xrEngine/xr_collide_form.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "Include/xrRender/RenderVisual.h"
#include "item/InHands.h"
#include "object/IPlayer.h"
#include "object/seats/SeatOccupant.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/IGame_Level.h"
#include "xrCDB/ICollisionForm.h"
#include "object/entity_alive.h"

int g_hud_wall_reaction = 1;

namespace
{
// Metres, unless said otherwise.
constexpr float clearance = 0.05f; // the room left between the muzzle and the obstacle
constexpr float reach_limit = 1.5f;
constexpr float barrel_min = 0.25f; // a pistol turns with the wrists, not with its barrel alone
constexpr float silencer_max = 0.35f;
constexpr float grip_near = 0.2f; // the arms fold no closer to the eye than this
constexpr float push_min = 0.04f;
constexpr float push_max = 0.18f;
constexpr float turn_default = 65.f; // degrees
constexpr float object_min = 0.25f; // the radius of the smallest object that counts: not a bottle, not a can

constexpr float rate_in = 16.f; // of the spring, 1/s
constexpr float rate_out = 8.f;
constexpr float shot_hold = 1.2f; // seconds after a shot the weapon stays near the line of fire
constexpr float shot_share = 0.35f;

// The probe looks at the middle, which counts twice, and at four corners round it. Their mean is what makes a railing
// or a door edge a gentle push instead of a jump.
constexpr Fvector2 probe_points[] = {
    { 0.f, 0.f }, { -0.12f, -0.1f }, { 0.12f, -0.1f }, { -0.12f, 0.1f }, { 0.12f, 0.1f }
};
constexpr u32 probe_corners = 4;
constexpr float probe_middle_weight = 2.f;

collide::rq_results probe_results;

// Creatures and what they carry are no walls: a body underfoot or a passer-by would shake the weapon.
bool counts_as_obstacle(const collide::ray_defs&, IGameObject* object, void*)
{
    if (object->H_Parent() || object->cast_entity_alive() || object->cast_inventory_item())
        return false;
    const ICollisionForm* form = object->GetCForm();
    return form && form->getRadius() >= object_min;
}

const SGameMtl* material_of(const collide::rq_result& hit)
{
    if (hit.element < 0)
        return nullptr;
    if (!hit.O)
        return GMLib.GetMaterialByIdx(u16(Level().ObjectSpace.GetStaticTris()[hit.element].face.material));
    IRenderVisual* visual = hit.O->Visual();
    IKinematics* model = visual ? visual->dcast_PKinematics() : nullptr;
    if (!model || u16(hit.element) >= model->LL_BoneCount())
        return nullptr;
    return GMLib.GetMaterialByIdx(model->LL_GetData(u16(hit.element)).game_mtl_idx);
}

// The hits come nearest first; false ends the query at the first solid one.
bool solid_hit(collide::rq_result& hit, void* nearest)
{
    const SGameMtl* material = material_of(hit);
    if (material && material->Flags.test(SGameMtl::flPassable | SGameMtl::flActorObstacle))
        return true;
    *static_cast<float*>(nearest) = hit.range;
    return false;
}
} // namespace

void hud_obstacle::load(const shared_str& hud_sect, IKinematics& model)
{
    m_enabled = !!READ_IF_EXISTS(pSettings, r_bool, hud_sect, "wall_reaction", true);
    m_reach_key = READ_IF_EXISTS(pSettings, r_float, hud_sect, "wall_reach", -1.f);
    m_push_key = READ_IF_EXISTS(pSettings, r_float, hud_sect, "wall_push", -1.f);
    m_turn_limit = deg2rad(READ_IF_EXISTS(pSettings, r_float, hud_sect, "wall_turn", turn_default));
    clamp(m_turn_limit, -PI_DIV_2, PI_DIV_2);
    m_silencer = model.LL_BoneID("wpn_silencer");
}

void hud_obstacle::reset()
{
    m_known = m_moved = m_contact = false;
    m_shot_hold = m_depth = m_speed = 0.f;
}

bool hud_obstacle::serves(const InHands& item) const
{
    return g_hud_wall_reaction && m_enabled && item.HudMeetsObstacles();
}

void hud_obstacle::apply(const attachable_hud_item& item, const Fmatrix& view, float aim, Fmatrix& trans)
{
    const InHands& held = *item.m_parent_hud_item;
    IPlayer* const player = the_player();
    if (!serves(held) || !player || held.HoldingActor() != player || !player->HUDview() ||
        GamePersistent().IsTuningHud())
    {
        reset();
        return;
    }

    const bool measured = m_known && measure(item);
    m_free = m_placed = trans;
    m_known = true;
    m_moved = false;

    if (held.HudShoots())
        m_shot_hold = shot_hold;
    else
        m_shot_hold = _max(m_shot_hold - Device.fTimeDelta, 0.f);

    const float share = 1.f - clampr(aim, 0.f, 1.f);
    float target = 0.f;
    if (measured && share > 0.f && !player->body().sitting() && !item.m_parent->scene_active())
    {
        target = overhang(view, &player->body());
        if (m_shot_hold > 0.f)
            target *= shot_share;
    }
    else
        m_contact = false;

    if (fis_zero(target) && fis_zero(m_depth))
        return;
    step(target, target > m_depth || m_shot_hold > 0.f ? rate_in : rate_out);

    Fmatrix moved;
    if (!offset(m_depth * share, moved))
        return;
    trans.mulB_43(moved);
    m_placed = trans;
    m_moved = true;
}

void hud_obstacle::undo(Fvector& point) const
{
    if (!m_moved)
        return;
    Fvector d, local;
    d.sub(point, m_placed.c);
    local.set(d.dotproduct(m_placed.i), d.dotproduct(m_placed.j), d.dotproduct(m_placed.k));
    m_free.transform_tiny(point, local);
}

// Reads the grip and the muzzle off the last frame. False while the item is not in front of the eye.
bool hud_obstacle::measure(const attachable_hud_item& item)
{
    // The hud matrix is a rotation, mirrored for the left-handed hud, so its transpose undoes it.
    const auto turned_back = [this](const Fvector& d)
    { return Fvector{ d.dotproduct(m_placed.i), d.dotproduct(m_placed.j), d.dotproduct(m_placed.k) }; };

    const Fmatrix& world = item.m_item_transform;
    Fmatrix place = Fidentity;
    place.i = turned_back(world.i);
    place.j = turned_back(world.j);
    place.k = turned_back(world.k);
    Fvector origin;
    origin.sub(world.c, m_placed.c);
    place.c = turned_back(origin);

    // How far forward a box of the model comes.
    const auto front_of = [](const Fmatrix& at, const Fvector& half)
    { return _abs(at.i.z) * half.x + _abs(at.j.z) * half.y + _abs(at.k.z) * half.z; };

    IKinematics& model = *item.m_model;
    const hud_item_measures& measures = item.m_measures;
    const u16 bones = model.LL_BoneCount();

    Fvector muzzle{};
    bool barrel = false;
    const bool fire_point = item.m_monolithic || measures.m_prop_flags.test(hud_item_measures::e_fire_point);
    if (fire_point && measures.m_fire_bone < bones)
    {
        model.LL_GetTransform(measures.m_fire_bone).transform_tiny(muzzle, measures.m_fire_point_offset);
        // a section may leave the fire point at the origin of the model, which is the grip
        barrel = item.m_monolithic || muzzle.magnitude() > clearance;
        place.transform_tiny(muzzle);
    }
    if (!barrel)
    {
        const Fbox& box = model.GetBox();
        Fvector half;
        muzzle.add(box.vMin, box.vMax).mul(0.5f);
        half.sub(box.vMax, muzzle);
        place.transform_tiny(muzzle);
        muzzle.z += front_of(place, half);
    }
    if (m_silencer < bones && model.LL_GetBoneVisible(m_silencer))
    {
        const Fobb& box = model.LL_GetBox(m_silencer);
        Fmatrix bone, local = Fidentity;
        local.i = box.m_rotate.i;
        local.j = box.m_rotate.j;
        local.k = box.m_rotate.k;
        local.c = box.m_translate;
        bone.mul_43(place, model.LL_GetTransform(m_silencer));
        bone.mulB_43(local);
        muzzle.z = _max(muzzle.z, _min(bone.c.z + front_of(bone, box.m_halfsize), muzzle.z + silencer_max));
    }

    // The item hangs on the grip; a model with the hands in it does not say where they hold it.
    Fvector grip = place.c;
    if (item.m_monolithic)
        grip.set(muzzle.x, muzzle.y - 0.05f, muzzle.z * 0.45f);
    if (grip.z < clearance || !_valid(grip) || !_valid(muzzle))
        return false;

    m_grip = grip;
    m_muzzle = muzzle;
    m_reach = _min(_max(m_reach_key >= 0.f ? m_reach_key : muzzle.z, grip.z), reach_limit);
    return true;
}

// How far the muzzle would be inside what stands in front of the eye, 0 with room enough.
float hud_obstacle::overhang(const Fmatrix& view, IGameObject* holder)
{
    const float room = m_reach + clearance;
    // half way between the line of sight and the barrel
    const float side = clampr(m_muzzle.x, -0.2f, 0.2f) * 0.5f;
    const float up = clampr(m_muzzle.y, -0.2f, 0.2f) * 0.5f;

    const auto probe = [&](u32 index)
    {
        Fvector ray;
        ray.mul(view.k, room);
        ray.mad(view.i, side + probe_points[index].x);
        ray.mad(view.j, up + probe_points[index].y);
        const float length = ray.magnitude();
        ray.div(length);
        float nearest = length;
        // from the eye: the start is never inside a wall
        const collide::ray_defs query(view.c, ray, length, CDB::OPT_CULL, collide::rqtBoth);
        Level().ObjectSpace.RayQuery(probe_results, query, solid_hit, &nearest, counts_as_obstacle, holder);
        return room * (1.f - nearest / length);
    };

    float sum = probe(0) * probe_middle_weight;
    u32 corner = 0;
    if (!m_contact)
    {
        // Nothing near a moment ago: the middle and the corners in turn are enough to notice an obstacle.
        m_corner = m_corner % probe_corners + 1;
        corner = m_corner;
        sum += probe(corner);
        if (sum < EPS_S)
            return 0.f;
    }
    for (u32 i = 1; i <= probe_corners; ++i)
        if (i != corner)
            sum += probe(i);

    m_contact = sum > EPS_S;
    return sum / (probe_middle_weight + float(probe_corners));
}

// A critically damped spring, solved exactly: the same motion at any frame rate.
void hud_obstacle::step(float target, float rate)
{
    const float dt = Device.fTimeDelta;
    const float away = m_depth - target;
    const float pull = m_speed + away * rate;
    const float fade = std::exp(-rate * dt);
    m_depth = target + (away + pull * dt) * fade;
    m_speed = (m_speed - pull * rate * dt) * fade;
    if (m_depth < 0.f || (fis_zero(target) && m_depth < 0.0005f))
        m_depth = m_speed = 0.f;
}

// The offset that takes the muzzle back by depth. The push comes first and gives out softly; the turn takes the rest.
bool hud_obstacle::offset(float depth, Fmatrix& result) const
{
    if (depth < 0.0005f)
        return false;

    const float room = m_push_key >= 0.f ? m_push_key : clampr((m_grip.z - grip_near) * 0.5f, push_min, push_max);
    const float push = room > EPS_S ? room * std::tanh(depth / room) : 0.f;

    float turn = 0.f;
    const float limit = _abs(m_turn_limit);
    if (limit > EPS_S)
    {
        const float barrel = _max(m_reach - m_grip.z, barrel_min);
        turn = std::acos(clampr(1.f - (depth - push) / barrel, 0.f, 1.f));
        turn = std::copysign(limit * std::tanh(turn / limit), m_turn_limit);
    }

    result.rotateX(-turn);
    Fvector grip;
    result.transform_dir(grip, m_grip);
    result.translate_over(m_grip.x - grip.x, m_grip.y - grip.y, m_grip.z - grip.z - push);
    return true;
}
