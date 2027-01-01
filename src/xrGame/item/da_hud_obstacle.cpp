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
#include "item/weapon_data.h"
#include "object/entity_alive.h"

int g_hud_wall_reaction = 1;

namespace
{
struct HandsObstacle
{
    float wall_turn; // degrees
    float clearance, reach_limit, barrel_min, silencer_max;
    float grip_near, grip_under, grip_back;
    float push_share, push_min, push_max;
    float least_depth;
    float object_min;
    float looks_within, looks_between;
    Fvector2 probe;
    float probe_middle_weight;
    float rate_in, rate_out;
    float shot_hold, shot_share;

    void Read(const Tuning::Section& in)
    {
        in(wall_turn, "wall_turn");
        in(clearance, "clearance");
        in(reach_limit, "reach_limit");
        in(barrel_min, "barrel_min", 0.01f);
        in(silencer_max, "silencer_max");
        in(grip_near, "grip_near");
        in(grip_under, "grip_under");
        in(grip_back, "grip_back");
        in(push_share, "push_share");
        in(push_min, "push_min");
        in(push_max, "push_max");
        in(least_depth, "least_depth");
        in(object_min, "object_min");
        in(looks_within, "looks_within", 0.f);
        in(looks_between, "looks_between");
        in(probe, "probe");
        in(probe_middle_weight, "probe_middle_weight", 0.f);
        in(rate_in, "rate_in");
        in(rate_out, "rate_out");
        in(shot_hold, "shot_hold");
        in(shot_share, "shot_share");
    }
};
const Tuning::Table<HandsObstacle> g_hands_obstacle{"engine_hands_obstacle"};

// The probe looks at the middle and at four corners round it, in shares of how far aside and up they are. Their mean is
// what makes a railing or a door edge a gentle push instead of a jump.
constexpr Fvector2 probe_points[] = { { 0.f, 0.f }, { -1.f, -1.f }, { 1.f, -1.f }, { -1.f, 1.f }, { 1.f, 1.f } };
constexpr u32 probe_corners = 4;

collide::rq_results probe_results;

// Creatures and what they carry are no walls: a body underfoot or a passer-by would shake the weapon.
bool counts_as_obstacle(const collide::ray_defs&, IGameObject* object, void*)
{
    if (object->H_Parent() || object->cast_entity_alive() || object->cast_inventory_item())
        return false;
    const ICollisionForm* form = object->GetCForm();
    return form && form->getRadius() >= g_hands_obstacle->object_min;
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
    m_turn_limit = deg2rad(READ_IF_EXISTS(pSettings, r_float, hud_sect, "wall_turn", g_hands_obstacle->wall_turn));
    clamp(m_turn_limit, -PI_DIV_2, PI_DIV_2);
    m_silencer = model.LL_BoneID(g_weapon_bones->silencer.c_str());
}

void hud_obstacle::reset()
{
    m_known = m_moved = m_contact = false;
    m_shot_hold = 0.f;
    m_depth = {};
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
        m_shot_hold = g_hands_obstacle->shot_hold;
    else
        m_shot_hold = _max(m_shot_hold - Device.fTimeDelta, 0.f);

    const float share = 1.f - clampr(aim, 0.f, 1.f);
    float target = 0.f;
    if (measured && share > 0.f && !player->body().sitting() && !item.m_parent->scene_active())
    {
        target = overhang(view, &player->body());
        if (m_shot_hold > 0.f)
            target *= g_hands_obstacle->shot_share;
    }
    else
        m_contact = false;

    if (fis_zero(target) && fis_zero(m_depth.value))
        return;
    step(target, target > m_depth.value || m_shot_hold > 0.f ? g_hands_obstacle->rate_in : g_hands_obstacle->rate_out);

    Fmatrix moved;
    if (!offset(m_depth.value * share, moved))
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

    const HandsObstacle& rules = *g_hands_obstacle;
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
        barrel = item.m_monolithic || muzzle.magnitude() > rules.clearance;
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
        muzzle.z = _max(muzzle.z, _min(bone.c.z + front_of(bone, box.m_halfsize), muzzle.z + rules.silencer_max));
    }

    // The item hangs on the grip; a model with the hands in it does not say where they hold it.
    Fvector grip = place.c;
    if (item.m_monolithic)
        grip.set(muzzle.x, muzzle.y - rules.grip_under, muzzle.z * rules.grip_back);
    if (grip.z < rules.clearance || !_valid(grip) || !_valid(muzzle))
        return false;

    m_grip = grip;
    m_muzzle = muzzle;
    m_reach = _min(_max(m_reach_key >= 0.f ? m_reach_key : muzzle.z, grip.z), rules.reach_limit);
    return true;
}

// How far the muzzle would be inside what stands in front of the eye, 0 with room enough.
float hud_obstacle::overhang(const Fmatrix& view, IGameObject* holder)
{
    const HandsObstacle& rules = *g_hands_obstacle;
    const float room = m_reach + rules.clearance;
    const float side = clampr(m_muzzle.x, -rules.looks_within, rules.looks_within) * rules.looks_between;
    const float up = clampr(m_muzzle.y, -rules.looks_within, rules.looks_within) * rules.looks_between;

    const auto probe = [&](u32 index)
    {
        Fvector ray;
        ray.mul(view.k, room);
        ray.mad(view.i, side + probe_points[index].x * rules.probe.x);
        ray.mad(view.j, up + probe_points[index].y * rules.probe.y);
        const float length = ray.magnitude();
        ray.div(length);
        float nearest = length;
        // from the eye: the start is never inside a wall
        const collide::ray_defs query(view.c, ray, length, CDB::OPT_CULL, collide::rqtBoth);
        Level().ObjectSpace.RayQuery(probe_results, query, solid_hit, &nearest, counts_as_obstacle, holder);
        return room * (1.f - nearest / length);
    };

    float sum = probe(0) * rules.probe_middle_weight;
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
    return sum / (rules.probe_middle_weight + float(probe_corners));
}

void hud_obstacle::step(float target, float rate)
{
    springs::swing(m_depth, target, rate / PI_MUL_2, 1.f, Device.fTimeDelta);
    if (m_depth.value < 0.f || (fis_zero(target) && m_depth.value < g_hands_obstacle->least_depth))
        m_depth = {};
}

// The offset that takes the muzzle back by depth. The push comes first and gives out softly; the turn takes the rest.
bool hud_obstacle::offset(float depth, Fmatrix& result) const
{
    const HandsObstacle& rules = *g_hands_obstacle;
    if (depth < rules.least_depth)
        return false;

    const float room = m_push_key >= 0.f ?
        m_push_key :
        clampr((m_grip.z - rules.grip_near) * rules.push_share, rules.push_min, rules.push_max);
    const float push = room > EPS_S ? room * std::tanh(depth / room) : 0.f;

    float turn = 0.f;
    const float limit = _abs(m_turn_limit);
    if (limit > EPS_S)
    {
        const float barrel = _max(m_reach - m_grip.z, rules.barrel_min);
        turn = std::acos(clampr(1.f - (depth - push) / barrel, 0.f, 1.f));
        turn = std::copysign(limit * std::tanh(turn / limit), m_turn_limit);
    }

    result.rotateX(-turn);
    Fvector grip;
    result.transform_dir(grip, m_grip);
    result.translate_over(m_grip.x - grip.x, m_grip.y - grip.y, m_grip.z - grip.z - push);
    return true;
}
