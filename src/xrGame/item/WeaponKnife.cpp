#include "StdAfx.h"
#include "item/da_gamepad_feedback.h"

#include "item/WeaponKnife.h"
#include "object/Level.h"
#include "xrEngine/xr_level_controller.h"
#include "Include/xrRender/Kinematics.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "level/Level_Bullet_Manager.h"
#include "xrSound/SoundTypes.h"
#include "xrCore/Animation/SkeletonMotions.hpp"
#include "base/Cartridge.h"
#include "base/combat/StateTimeline.h"
#include "base/combat/WeaponMount.h"
#include "base/combat/WeaponStats.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/HudSound.h"
#include "object/IPlayer.h"
#include "object/item_brief.h"
#include "base/section_defs.h"
#include "object/ShootingObject.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/xr_collide_form.h"
#include "base/inventory_space.h"
#include "xrCore/Tuning.h"

namespace
{
struct KnifeRules
{
    float victims_within;
    float light_spread, heavy_spread; // m2
    float stuck_hit, stuck_reach;

    void Read(const Tuning::Section& in)
    {
        in(victims_within, "victims_within");
        in(light_spread, "light_spread");
        in(heavy_spread, "heavy_spread");
        in(stuck_hit, "stuck_hit");
        in(stuck_reach, "stuck_reach");
    }
};
const Tuning::Table<KnifeRules> g_knife{"engine_knife"};
} // namespace

CWeaponKnife::CWeaponKnife()
{
    SetState(eHidden);
    SetNextState(eHidden);
    knife_material_idx = (u16)-1;
}

CWeaponKnife::~CWeaponKnife() {}
void CWeaponKnife::Load(LPCSTR section)
{
    // verify class
    inherited::Load(section);

    m_sounds.LoadSound(section, "snd_draw", "sndShow", true, HudSoundUse(SOUND_TYPE_WEAPON_RECHARGING, "draw"));
    m_sounds.LoadSound(section, "snd_holster", "sndHide", true, HudSoundUse(SOUND_TYPE_WEAPON_RECHARGING, "holster"));
    m_sounds.LoadSound(section, "snd_shoot", "sndShot", false, HudSoundUse(SOUND_TYPE_WEAPON_SHOOTING, "blade"));
    m_sounds.LoadSound(section, "snd_shoot", "sndStab", false, HudSoundUse(SOUND_TYPE_NO_SOUND, "blade"));

    m_knife = &def_of<KnifeDef>(section);
    m_blow = &m_knife->light;
    knife_material_idx = GMLib.GetMaterialIdx(m_knife->material.c_str());
}

void CWeaponKnife::OnStateSwitch(u32 S, u32 oldState)
{
    inherited::OnStateSwitch(S, oldState);
    switch (S)
    {
    case eIdle: switch2_Idle(); break;
    case eShowing: switch2_Showing(); break;
    case eHiding:
    {
        if (oldState != eHiding)
            switch2_Hiding();
        break;
    }
    case eHidden: switch2_Hidden(); break;
    case eFire:
    case eFire2:
        m_blow = S == eFire ? &m_knife->light : &m_knife->heavy;
        switch2_Attacking(S);
        break;
    }
}

void CWeaponKnife::KnifeStrike(const Fvector& pos, const Fvector& dir)
{
    if (!m_knife->wide)
    {
        MakeShot(pos, dir);
        return;
    }

    if (TryPick(pos, dir, m_blow->distance))
    {
        MakeShot(pos, dir, float(AsLight() ? m_knife->light.hits_per_victim : m_knife->heavy.hits));
        return;
    }

    const ScratchScope scratch;
    // All its room at once: it is filled inside a scope of the search.
    shot_targets_t dest_hits(scratch, m_blow->hits);

    if (SelectHitsToShot(dest_hits, pos))
    {
        float tmp_k_hit = 1.0f;
        for (shot_targets_t::const_iterator i = dest_hits.begin(), ie = dest_hits.end(); i != ie; ++i)
        {
            Fvector shot_dir;
            shot_dir.set(*i).sub(pos).normalize();
            MakeShot(pos, shot_dir, tmp_k_hit);
            tmp_k_hit *= m_knife->next_hit_factor;
        }
        return;
    }

    MakeShot(pos, dir);
}

// To the bullets a blade is a bullet that goes no farther than the arm.
CCartridge CWeaponKnife::Blade(float hit) const
{
    CCartridge cartridge;
    cartridge.param_s.buckShot = 1;
    cartridge.param_s.impair = 1.0f;
    cartridge.param_s.kDisp = 1.0f;
    cartridge.param_s.kHit = hit;
    cartridge.param_s.kImpulse = 1.0f;
    cartridge.param_s.kPierce = 1.0f;
    cartridge.param_s.kAP = EPS_L;
    cartridge.m_flags.set(CCartridge::cfTracer, FALSE);
    cartridge.m_flags.set(CCartridge::cfRicochet, FALSE);
    cartridge.param_s.fWallmarkSize = m_knife->mark_size;
    cartridge.bullet_material_idx = knife_material_idx;
    return cartridge;
}

void CWeaponKnife::MakeShot(Fvector const& pos, Fvector const& dir, float const k_hit)
{
    const CCartridge cartridge = Blade(k_hit);

    while (m_magazine.size() < 2)
        m_magazine.push_back(cartridge);

    PlaySound("sndShot", pos);
    if (ParentIsActor())
        GamepadFeel::KnifeBlow(k_hit);

    const bool light = m_blow == &m_knife->light;
    const SVolley volley{
        .position = pos,
        .cartridge = cartridge,
        .speed = m_stats.bullet_speed,
        .power = light ? m_stats.hit_power[combat::master] : m_blow->power,
        .impulse = light ? m_stats.hit_impulse : m_blow->impulse,
        .max_dist = m_knife->wide ? m_blow->distance + m_blow->radius : m_stats.distance,
        .parent_id = H_Parent()->ID(),
        .weapon_id = ID(),
        .hit_type = m_blow->type,
    };
    Level().BulletManager().AddBullets(volley, 1, [&](u32) { return dir; });
}

void CWeaponKnife::StickInto(const Fvector& pos, const Fvector& dir, bool first, bool splash)
{
    const CCartridge cartridge = Blade(1.f);
    PlaySound(first ? "sndShot" : "sndStab", pos);
    if (ParentIsActor())
        GamepadFeel::KnifeBlow(1.f);
    const SVolley volley{
        .position = pos,
        .cartridge = cartridge,
        .speed = m_stats.bullet_speed,
        .power = g_knife->stuck_hit,
        .impulse = g_knife->stuck_hit,
        .max_dist = g_knife->stuck_reach,
        .parent_id = H_Parent()->ID(),
        .weapon_id = ID(),
        .hit_type = m_knife->light.type,
        .dust = splash,
    };
    Level().BulletManager().AddBullets(volley, 1, [&](u32) { return dir; });
}

void CWeaponKnife::OnKnifeStrike(u32 state)
{
    if (state != eFire && state != eFire2)
        return;

    if (H_Parent())
    {
        const combat::Line line = LineOfFire();
        KnifeStrike(line.position, line.direction);
    }
}

void CWeaponKnife::OnStateAct(u32 state)
{
    inherited::OnStateAct(state);
    if (attackStarted || m_timeline.act_named())
        OnKnifeStrike(state);
}

void CWeaponKnife::OnAnimationEnd(u32 state)
{
    switch (state)
    {
    case eHiding: SwitchState(eHidden); break;

    case eFire:
    case eFire2:
    {
        u32 time = 0;
        if (attackStarted)
        {
            attackStarted = false;

            if (state == eFire)
                time = PlayHUDMotion("anm_attack_end", "anim_shoot1_end", FALSE, this, state);
            else // eFire2
                time = PlayHUDMotion("anm_attack2_end", "anim_shoot2_end", FALSE, this, state);
        }
        if (time == 0)
        {
            SwitchState(eIdle);
        }
        break;
    }
    case eShowing:
    case eIdle: SwitchState(eIdle); break;

    default: inherited::OnAnimationEnd(state);
    }
}

void CWeaponKnife::switch2_Attacking(u32 state)
{
    if (IsPending())
        return;

    // No mix-in: the reference starts the swing at frame 0. Blending it in from idle both
    // truncates the visible part of the strike and stacks blends on the item model, whose
    // root bone is overwritten while attached to the hands.
    if (state == eFire)
        PlayHUDMotion("anm_attack", "anim_shoot1_start", FALSE, this, state);
    else // eFire2
        PlayHUDMotion("anm_attack2", "anim_shoot2_start", FALSE, this, state);

    attackStarted = true;
    SetPending(TRUE);
}

void CWeaponKnife::switch2_Idle()
{
    VERIFY(GetState() == eIdle);

    PlayAnimIdle();
    SetPending(FALSE);
}

void CWeaponKnife::switch2_Hiding()
{
    FireEnd();
    VERIFY(GetState() == eHiding);
    PlaySound("sndHide", get_LastFP());
    PlayHUDMotion("anm_hide", "anim_hide", TRUE, this, GetState());
}

void CWeaponKnife::switch2_Hidden()
{
    signal_HideComplete();
    SetPending(FALSE);
}

void CWeaponKnife::switch2_Showing()
{
    VERIFY(GetState() == eShowing);
    PlaySound("sndShow", get_LastFP());
    PlayHUDMotion("anm_show", "anim_draw", FALSE, this, GetState());
}

void CWeaponKnife::FireStart()
{
    inherited::FireStart();
    SwitchState(eFire);
}

void CWeaponKnife::Fire2Start() { SwitchState(eFire2); }
bool CWeaponKnife::Action(u16 cmd, u32 flags)
{
    if (inherited::Action(cmd, flags))
        return true;
    switch (cmd)
    {
    case kWPN_ZOOM:
        if (flags & CMD_START && !IsPending() && !(ParentIsActor() && the_player()->KillByKnife(this)))
            Fire2Start();
        return true;
    }
    return false;
}

ItemBrief CWeaponKnife::Brief() const
{
    ItemBrief brief;
    brief.icon = cNameSect();
    return brief;
}

static bool intersect(Fsphere const& bone, Fsphere const& query)
{
    return bone.P.distance_to_sqr(query.P) < _sqr(bone.R + query.R);
}

static bool intersect(Fobb bone, Fsphere const& query)
{
    Fmatrix transform;
    bone.m_halfsize.add(Fvector().set(query.R, query.R, query.R));
    bone.xform_full(transform);
    transform.invert();

    Fvector new_position;
    transform.transform_tiny(new_position, query.P);

    return (new_position.x >= -1.f) && (new_position.y >= -1.f) && (new_position.z >= -1.f) &&
        (new_position.x <= 1.f) && (new_position.y <= 1.f) && (new_position.z <= 1.f);
}

static bool intersect(Fcylinder const& bone, Fsphere const& query)
{
    Fvector const bone2query = Fvector().sub(query.P, bone.m_center);
    float const axe_projection = bone2query.dotproduct(bone.m_direction);
    float const half_height = bone.m_height / 2.f;
    if (_abs(axe_projection) > half_height + query.R)
        return false;

    VERIFY(bone2query.square_magnitude() >= _sqr(axe_projection));
    float const axe_projection2_sqr = bone2query.square_magnitude() - _sqr(axe_projection);
    if (axe_projection2_sqr > _sqr(bone.m_radius + query.R))
        return false;

    if (_abs(axe_projection) <= half_height)
        return true;

    if (axe_projection2_sqr <= _sqr(bone.m_radius))
        return true;

    Fvector const center_direction = Fvector(bone.m_direction).mul(axe_projection >= 0.f ? 1.f : -1.f);
    Fvector const circle_center = Fvector(bone.m_center).mad(center_direction, half_height);
    Fvector const circle2sphere = Fvector().sub(query.P, circle_center);
    float const distance2plane = circle2sphere.dotproduct(center_direction);
    VERIFY(distance2plane > 0.f);
    VERIFY(_sqr(query.R) >= _sqr(distance2plane));
    float const circle_radius = _sqrt(_sqr(query.R) - _sqr(distance2plane));
    Fvector const sphere_circle_center = Fvector(query.P).mad(center_direction, -distance2plane);
    float const distance2center_sqr = circle_center.distance_to_sqr(sphere_circle_center);
    return distance2center_sqr <= _sqr(bone.m_radius + circle_radius);
}

void CWeaponKnife::fill_shapes_list(
    CEntityAlive const* entity, Fvector const& camera_endpos, victims_shapes_list_t& dest_shapes)
{
    VERIFY(entity);
    if (!entity)
        return;

    CCF_Skeleton* tmp_skeleton = smart_cast<CCF_Skeleton*>(entity->GetCForm());
    if (!tmp_skeleton)
        return;

    Fvector basis_vector;
    float max_dist;
    make_hit_sort_vectors(basis_vector, max_dist);
    Fvector camendpos2;
    camendpos2.set(camera_endpos).mul(basis_vector);

    for (const SkeletonCollider::Shape& shape : tmp_skeleton->shapes())
    {
        if (!shape.valid())
            continue;
        Fvector tmp_pos = shape.center();
        tmp_pos.mul(basis_vector);
        float bone_dist = tmp_pos.distance_to_sqr(camendpos2);
        if (bone_dist < max_dist)
            dest_shapes.push_back({&shape, bone_dist, entity->ID()});
    }
}

void CWeaponKnife::fill_shots_list(
    victims_shapes_list_t const& victims_shapes, Fsphere const& query, shot_targets_t& dest_shots)
{
    m_victims_hits_count.clear();
    for (victim_shape const& victim : victims_shapes)
    {
        if (dest_shots.size() >= m_blow->hits)
            return;

        bool intersect_res = false;
        Fvector target_pos;
        SkeletonCollider::Shape const& shape = *victim.m_shape;
        switch (shape.type)
        {
        case SBoneShape::stBox:
        {
            Fobb tmp_obb;
            tmp_obb.xform_set(shape.box.frame);
            tmp_obb.m_halfsize = shape.box.half;
            intersect_res = intersect(tmp_obb, query);
            break;
        };
        case SBoneShape::stSphere:
        {
            intersect_res = intersect(shape.s_sphere, query);
            break;
        }
        break;
        case SBoneShape::stCylinder:
        {
            intersect_res = intersect(shape.c_cylinder, query);
            break;
        }
        break;
        }; // switch (tmp_bone_data.shape.type)*/
        if (intersect_res)
        {
            victims_hits_count_t::iterator tmp_vhits_iter = m_victims_hits_count.find(victim.m_victim_id);
            if (m_blow->hits_per_victim && (tmp_vhits_iter == m_victims_hits_count.end()))
            {
                m_victims_hits_count.insert_or_assign(victim.m_victim_id, u16(1));
            }
            else if (m_blow->hits_per_victim && (tmp_vhits_iter->second < m_blow->hits_per_victim))
            {
                ++tmp_vhits_iter->second;
            }
            else if (m_blow->hits_per_victim)
            {
                continue;
            }
            target_pos = shape.center();
            dest_shots.push_back(target_pos);
        }
    }
}

void CWeaponKnife::make_hit_sort_vectors(Fvector& basis_hit_specific, float& max_dist)
{
    if (AsLight())
    {
        basis_hit_specific.set(0.f, 1.f, 0.f);
        max_dist = g_knife->light_spread;
    }
    else
    {
        basis_hit_specific.set(1.f, 0.f, 0.f);
        max_dist = g_knife->heavy_spread;
    }
}

u32 CWeaponKnife::SelectHitsToShot(shot_targets_t& dst_dirs, Fvector const& f_pos)
{
    Fmatrix parent_xform;
    Fvector fendpos;
    Fsphere query_sphere;

    dst_dirs.clear();
    if (!SelectBestHitVictim(f_pos, parent_xform, fendpos, query_sphere))
        return 0;

    const ScratchScope scratch;
    victims_shapes_list_t tmp_shapes_list(scratch);
    for (ISpatial* const spatial : m_spartial_query_res)
    {
        IGameObject* const tmp_obj = spatial->dcast_GameObject();
        VERIFY(tmp_obj);
        if (CEntityAlive const* const victim = smart_cast<CEntityAlive*>(tmp_obj))
            fill_shapes_list(victim, fendpos, tmp_shapes_list);
    }
    std::sort(tmp_shapes_list.begin(), tmp_shapes_list.end(),
        [](victim_shape const& left, victim_shape const& right) { return left.m_distance < right.m_distance; });
    fill_shots_list(tmp_shapes_list, query_sphere, dst_dirs);

    return static_cast<u32>(dst_dirs.size());
}

bool CWeaponKnife::SelectBestHitVictim(
    Fvector const& f_pos, Fmatrix& parent_xform, Fvector& fendpos_dest, Fsphere& query_sphere)
{
    IPlayer* const tmp_parent = player_of(H_Parent());
    VERIFY(tmp_parent);
    if (!tmp_parent)
        return false;

    if (GetHUDmode())
        parent_xform = tmp_parent->Cameras().hands().matrix();
    else
        return false;

    Fvector direction;
    parent_xform.transform_dir(direction, m_blow->direction);
    fendpos_dest.set(f_pos).mad(direction, m_blow->distance);
    query_sphere.set(fendpos_dest, m_blow->radius);

    m_spartial_query_res.clear();
    g_pGamePersistent->SpatialSpace.q_sphere(m_spartial_query_res, STYPE_COLLIDEABLE, fendpos_dest, m_blow->radius);

    if (AsHeavy() && !m_spartial_query_res.empty())
    {
        spartial_base_t::value_type tmp_best_victim = nullptr;
        best_victim_selector tmp_selector(H_Parent()->ID(), fendpos_dest, g_knife->victims_within, tmp_best_victim);
        std::for_each(m_spartial_query_res.begin(), m_spartial_query_res.end(), tmp_selector);
        m_spartial_query_res.clear();
        if (tmp_best_victim)
            m_spartial_query_res.push_back(tmp_best_victim);
    }
    else
    {
        victim_filter tmp_filter(H_Parent()->ID(), fendpos_dest, g_knife->victims_within);
        m_spartial_query_res.erase(std::remove_if(m_spartial_query_res.begin(), m_spartial_query_res.end(), tmp_filter),
            m_spartial_query_res.end());
    }
    return !m_spartial_query_res.empty();
}

IGameObject* CWeaponKnife::TryPick(Fvector const& start_pos, Fvector const& dir, float const dist)
{
    collide::ray_defs tmp_rdefs(start_pos, dir, dist, CDB::OPT_FULL_TEST, collide::rqtObject);
    m_ray_query_results.r_clear();
    VERIFY(H_Parent());

    struct FirstHit
    {
        const u16 except_id;
        IGameObject* object{};
    } hit{H_Parent()->ID()};
    const auto take_first = [](collide::rq_result& result, void* to) -> bool
    {
        FirstHit& first = *static_cast<FirstHit*>(to);
        if (!result.O || result.O->ID() == first.except_id)
            return true;
        first.object = result.O;
        return false;
    };
    Level().ObjectSpace.RayQuery(m_ray_query_results, tmp_rdefs, take_first, &hit, nullptr, nullptr);
    return hit.object;
}

// predicates implementation

CWeaponKnife::victim_filter::victim_filter(u16 except_id, Fvector const& pos, float query_distance)
    : m_except_id(except_id), m_start_pos(pos), m_query_distance(query_distance)
{
}

CWeaponKnife::victim_filter::victim_filter(victim_filter const& copy)
    : m_except_id(copy.m_except_id), m_start_pos(copy.m_start_pos), m_query_distance(copy.m_query_distance)
{
}

bool CWeaponKnife::victim_filter::operator()(spartial_base_t::value_type const& left) const
{
    IGameObject* const tmp_obj = left->dcast_GameObject();
    VERIFY(tmp_obj);
    if (!tmp_obj)
        return true;

    if (tmp_obj->ID() == m_except_id)
        return true;

    CEntityAlive* const tmp_actor = smart_cast<CEntityAlive*>(tmp_obj);
    if (!tmp_actor)
        return true;

    Fvector obj_pos;
    tmp_actor->Center(obj_pos);

    Fvector tmp_dir = Fvector(obj_pos).sub(m_start_pos);
    float const tmp_dist = tmp_dir.magnitude();

    if (tmp_dist > m_query_distance)
        return true;

    return false;
}

CWeaponKnife::best_victim_selector::best_victim_selector(
    u16 except_id, Fvector const& pos, float const query_distance, spartial_base_t::value_type& dest_result)
    : m_start_pos(pos), m_query_distance(query_distance), m_except_id(except_id), m_dest_result(dest_result)
{
    m_dest_result = nullptr;
}

void CWeaponKnife::best_victim_selector::operator()(spartial_base_t::value_type const& left)
{
    IGameObject* const tmp_obj = left->dcast_GameObject();
    VERIFY(tmp_obj);
    if (!tmp_obj)
        return;

    if (tmp_obj->ID() == m_except_id)
        return;

    CEntityAlive* const tmp_actor = smart_cast<CEntityAlive*>(tmp_obj);
    if (!tmp_actor)
        return;

    Fvector obj_pos;
    tmp_actor->Center(obj_pos);

    Fvector tmp_dir = Fvector(obj_pos).sub(m_start_pos);
    float const tmp_dist = tmp_dir.magnitude();
    tmp_dir.normalize();

    if (tmp_dist > m_query_distance)
        return;

    if (!m_dest_result || (m_min_dist > tmp_dist))
    {
        m_dest_result = left;
        m_min_dist = tmp_dist;
        return;
    }
}

CWeapon::SCompareStats CWeaponKnife::CompareStats() const
{
    SCompareStats stats;
    stats.damage = m_stats.hit_power[combat::master];
    stats.damage_heavy = m_knife->heavy.power;
    stats.wear = m_stats.wear;
    return stats;
}
