////////////////////////////////////////////////////////////////////////////
//	Module 		: sight_manager.cpp
//	Created 	: 27.12.2003
//  Modified 	: 27.12.2003
//	Author		: Dmitriy Iassenev
//	Description : Sight manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "creature/sight_manager.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/stalker_movement_manager_smart_cover.h"
#include "creature/aimers_weapon.h"
#include "creature/aimers_bone.h"
#include "creature/stalker_animation_manager.h"
#include "creature/stalker_bones.h"
#include "item/Weapon.h"
#include "base/ai_monster_space.h"
#include "object/animation_movement_controller.h"
#include "creature/CustomMonster.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "object/script_game_object.h"
#include "base/section_defs.h"
#include "creature/sight_action.h"
#include "creature/sight_control_action.h"
#include "base/sight_manager_space.h"
#include "creature/stalker_movement_manager_base.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrCore/Animation/Springs.h"
#include "xrCore/Tuning.h"

using MonsterSpace::SBoneRotation;

namespace
{
// configs\engine\stalker_sight.ltx; angles in radians
struct SightData
{
    Fvector aiming_shares, free_shares; // of the head, the shoulders and the spine
    float shares_rate;
    float far_away, aims_far_away;
    float most_left, most_right; // degrees, as in the section of a stalker
    float aims_before_end, faces_from;
    u32 faces_for; // ms
    float swings_at, leads_most, leads_rate, scene_speed;
    float slows_from, slowest, behind_within;

    void Read(const Tuning::Section& in)
    {
        in(aiming_shares, "aiming_shares");
        in(free_shares, "free_shares");
        in(shares_rate, "shares_rate");
        in(far_away, "far_away");
        in(aims_far_away, "aims_far_away");
        in(most_left, "most_left");
        in(most_right, "most_right");
        in(aims_before_end, "aims_before_end");
        in(faces_from, "faces_from");
        in(faces_for, "faces_for");
        in(swings_at, "swings_at");
        in(leads_most, "leads_most", 0.f);
        in(leads_rate, "leads_rate");
        in(scene_speed, "scene_speed");
        in(slows_from, "slows_from", EPS);
        in(slowest, "slowest");
        in(behind_within, "behind_within");
        for (float* const angle :
            {&aims_before_end, &faces_from, &swings_at, &leads_most, &slows_from, &slowest, &behind_within})
            *angle = deg2rad(*angle);
    }
};
const Tuning::Table<SightData> g_sight{"engine_stalker_sight"};
} // namespace

// How far, how fast and with which bones a person looks aside ([ai_social_glance] of dead_air_x64_ai.ltx, and where it is
// silent configs\engine\stalker_sight.ltx).
struct GlanceRules
{
    GlanceRules() = default;
    GlanceRules(const CInifile& ini, const shared_str& section);

    void Read(const Tuning::Section& in)
    {
        each_key([&in](const pcstr key, float& value) { in(value, key); });
    }
    void each_key(const auto& number)
    {
        number("yaw_deg", yaw);
        number("pitch_deg", pitch);
        number("speed_deg", speed);
        number("spine", shares[0]);
        number("shoulder", shares[1]);
        number("head", shares[2]);
        number("far_m", far_m);
    }

    float yaw{}, pitch{}, speed{}; // degrees in the table, radians in the rules
    float shares[3]{};
    float far_m{};
};
const Tuning::Table<GlanceRules> g_glance{"engine_stalker_glance"};

GlanceRules::GlanceRules(const CInifile& ini, const shared_str& section) : GlanceRules(*g_glance)
{
    each_key([&](const pcstr key, float& value) { value = ini.read_if_exists<float>(section, key, value); });
    yaw = deg2rad(yaw);
    pitch = deg2rad(pitch);
    speed = deg2rad(speed);
}

CSightManager::CSightManager(CAI_Stalker* object) : inherited(object), m_arms(*object)
{
}

void CSightManager::Load(LPCSTR section) {}
void CSightManager::reinit()
{
    inherited::reinit();
    m_enabled = true;
    m_turning_in_place = false;
    m_glance_object = u16(-1);
    m_glance_yaw = m_glance_pitch = 0.f;
    m_arms.reset();
    m_face_until = 0;
    m_look = 0.f;
    m_lead = {};

    VERIFY(_valid(g_sight->free_shares));
    m_current.m_head.m_factor = g_sight->free_shares.x;
    m_current.m_shoulder.m_factor = g_sight->free_shares.y;
    m_current.m_spine.m_factor = g_sight->free_shares.z;
}

void CSightManager::reload(LPCSTR section)
{
    m_bones = &def_of<StalkerBones>(object().cNameSect());
    m_glance_rules = &def_of<GlanceRules>("ai_social_glance");
    m_max_left_angle = deg2rad(READ_IF_EXISTS(pSettings, r_float, section, "max_left_torso_angle", g_sight->most_left));
    m_max_right_angle =
        deg2rad(READ_IF_EXISTS(pSettings, r_float, section, "max_right_torso_angle", g_sight->most_right));
}

void CSightManager::vfValidateAngleDependency(float x1, float& x2, float x3)
{
    float const _x2 = angle_normalize_signed(x2 - x1);
    float const _x3 = angle_normalize_signed(x3 - x1);
    if (_x2 * _x3 >= 0.f)
        return;

    if (_abs(_x2) + _abs(_x3) <= PI)
        return;

    x2 = x3;
}

float g_ai_aim_min_speed = 0.24f; // PI_DIV_8 / 2.f; //Alundaio
float g_ai_aim_min_angle = PI_DIV_8 / 2.f;
float g_ai_aim_max_angle = PI_DIV_4;
BOOL g_ai_aim_use_smooth_aim = 1;

static inline float select_speed(
    float const distance, float const speed, float const min_speed, float const min_distance, float const max_distance)
{
    VERIFY(max_distance > min_distance);

    if (speed <= min_speed)
        return speed;

    if (distance < min_distance)
        return min_speed;

    if (distance >= max_distance)
        return speed;

    float const factor = (distance - min_distance) / (max_distance - min_distance);
    return min_speed + factor * (speed - min_speed);
}

void CSightManager::Exec_Look(float time_delta)
{
    SBoneRotation& body = object().movement().m_body;
    SBoneRotation& head = object().movement().m_head;

    switch (current_action().sight_type())
    {
    case SightManager::eSightTypePosition:
    case SightManager::eSightTypeFirePosition:
    case SightManager::eSightTypeObject:
    case SightManager::eSightTypeFireObject: break;
    default: m_arms.looks_at(g_sight->far_away);
    }
    m_arms.follow(time_delta, m_enabled && m_aiming_type == aiming_none);

    if (object().body_carried())
        body.target = body.current;

    // normalizing torso angles
    body.current.yaw = angle_normalize_signed(body.current.yaw);
    body.current.pitch = angle_normalize_signed(body.current.pitch);
    body.target.yaw = angle_normalize_signed(body.target.yaw);
    body.target.pitch = angle_normalize_signed(body.target.pitch);

    // normalizing head angles
    head.current.yaw = angle_normalize_signed(head.current.yaw);
    head.current.pitch = angle_normalize_signed(head.current.pitch);
    head.target.yaw = angle_normalize_signed(head.target.yaw);
    head.target.pitch = angle_normalize_signed(head.target.pitch);

    float body_speed = body.speed;
    if (current_action().change_body_speed())
        body_speed = current_action().body_speed();

    float head_speed = head.speed;
    if (current_action().change_head_speed())
        head_speed = current_action().head_speed();

    vfValidateAngleDependency(body.current.yaw, body.target.yaw, head.current.yaw);

    m_object->angle_lerp_bounds(body.current.yaw, body.target.yaw,
        select_speed(angle_difference(body.current.yaw, body.target.yaw), body_speed, g_ai_aim_min_speed,
            g_ai_aim_min_angle, g_ai_aim_max_angle),
        time_delta);
    m_object->angle_lerp_bounds(body.current.pitch, body.target.pitch,
        select_speed(angle_difference(body.current.pitch, body.target.pitch), body_speed, g_ai_aim_min_speed,
            g_ai_aim_min_angle, g_ai_aim_max_angle),
        time_delta);

    m_object->angle_lerp_bounds(head.current.yaw, head.target.yaw,
        select_speed(angle_difference(head.current.yaw, head.target.yaw), head_speed, g_ai_aim_min_speed,
            g_ai_aim_min_angle, g_ai_aim_max_angle),
        time_delta);
    m_object->angle_lerp_bounds(head.current.pitch, head.target.pitch,
        select_speed(angle_difference(head.current.pitch, head.target.pitch), head_speed, g_ai_aim_min_speed,
            g_ai_aim_min_angle, g_ai_aim_max_angle),
        time_delta);

    if (enabled())
    {
        compute_aiming(time_delta, head_speed);
        current_action().on_frame();
    }

    if (object().body_carried())
        return;

    Fmatrix& m = m_object->XFORM();
    float h = -body.current.yaw;
    float _sh = _sin(h), _ch = _cos(h);
    m.i.set(_ch, 0.f, _sh);
    m._14_ = 0.f;
    m.j.set(0.f, 1.f, 0.f);
    m._24_ = 0.f;
    m.k.set(-_sh, 0.f, _ch);
    m._34_ = 0.f;
}

void CSightManager::setup(const CSightAction& sight_action)
{
    // He looks on as he does: what is no number would go into his bones, his place and his body.
    if (!sight_action.says_where())
        return;

    if (m_actions.size() > 1)
        clear();

    if (!m_actions.empty() && (*(*m_actions.begin()).second == sight_action))
        return;

    clear();
    add_action(0, xr_new<CSightControlAction>(1.f, u32(-1), sight_action));
}

void CSightManager::update()
{
    forget_lost();

    if (!enabled())
        return;

    if (!fis_zero(object().movement().speed()))
    {
        m_turning_in_place = false;
        inherited::update();
        return;
    }

    if (!m_turning_in_place)
    {
        float most = left_angle(-object().movement().m_head.current.yaw, -object().movement().m_body.current.yaw) ?
            m_max_left_angle :
            m_max_right_angle;
        if (!m_arms.staged())
        {
            // Who aims turns his feet before his chest is at its end; who has to face it whole, long before that.
            const float aims_from = barrel::g_hold->most_chest - g_sight->aims_before_end;
            if (m_arms.aims_in_vain() || Device.dwTimeGlobal < m_face_until)
                most = _min(most, g_sight->faces_from);
            else if (use_torso_look())
                most = _min(most, aims_from);
        }
        if (angle_difference(object().movement().m_body.current.yaw, object().movement().m_head.current.yaw) > most)
        {
            m_turning_in_place = true;
            //			Msg				("%6d started turning in place",Device.dwTimeGlobal);
            object().movement().m_body.target.yaw = object().movement().m_head.current.yaw;
        }
        else
            object().movement().m_body.target.yaw = object().movement().m_body.current.yaw;

        inherited::update();
        return;
    }

    if (angle_difference(object().movement().m_body.current.yaw, object().movement().m_head.target.yaw) > EPS_L)
    {
        object().movement().m_body.target.yaw = object().movement().m_head.target.yaw;
    }
    else
    {
        m_turning_in_place = false;
        //		Msg					("%6d stopped turning in place",Device.dwTimeGlobal);
        object().movement().m_body.target.yaw = object().movement().m_body.current.yaw;
    }

    inherited::update();
}

void CSightManager::face() { m_face_until = Device.dwTimeGlobal + g_sight->faces_for; }

void CSightManager::forget_lost()
{
    for (const setup_pair& action : actions())
        action.second->forget_lost();
}

Fvector CSightManager::object_position() const
{
    CGameObject const* object = &current_action().object();
    Fvector look_pos;
    object->Center(look_pos);

    const CEntityAlive* entity_alive = smart_cast<const CEntityAlive*>(object);
    if (!entity_alive || entity_alive->g_Alive())
    {
        look_pos.x = object->Position().x;
        look_pos.z = object->Position().z;
    }

    Fvector my_position = m_object->eye_matrix.c;
    Fvector target = look_pos;
    if (!aim_target(my_position, target, object))
        target = look_pos;

    return (target);
}

Fvector CSightManager::aiming_position() const
{
    Fvector result;

    float const fake_distance = g_sight->aims_far_away;

    using namespace SightManager;

    switch (current_action().sight_type())
    {
    case eSightTypeCurrentDirection:
    {
        VERIFY2(_valid(object().Position()), make_string("[%f][%f][%f]", VPUSH(object().Position())));
        VERIFY2(_valid(-object().movement().m_head.current.yaw),
            make_string("%f", -object().movement().m_head.current.yaw));
        VERIFY2(_valid(-object().movement().m_head.current.yaw),
            make_string("%f", -object().movement().m_head.current.pitch));
        VERIFY(_valid(
            Fvector().setHP(-object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch)));
        result.mad(object().Position(),
            Fvector().setHP(-object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch),
            fake_distance);

        VERIFY2(result.magnitude() < 100000.f,
            make_string("[%f][%f][%f] [%f][%f] [%f]", VPUSH(object().Position()),
                -object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch, fake_distance));
        VERIFY(_valid(result));
        break;
    }
    case eSightTypePathDirection:
    {
        result.mad(object().Position(),
            Fvector().setHP(-object().movement().m_head.target.yaw, -object().movement().m_head.target.pitch),
            fake_distance);
        VERIFY2(result.magnitude() < 100000.f,
            make_string("[%f][%f][%f] [%f][%f] [%f]", VPUSH(object().Position()),
                -object().movement().m_head.target.yaw, -object().movement().m_head.target.pitch, fake_distance));
        VERIFY(_valid(result));
        break;
    }
    case eSightTypeDirection:
    {
        VERIFY(_valid(current_action().vector3d()));
        result.mad(object().Position(), current_action().vector3d(), fake_distance);
        VERIFY2(result.magnitude() < 100000.f, make_string("[%f][%f][%f] [%f][%f][%f] [%f]", VPUSH(object().Position()),
                                                   VPUSH(current_action().vector3d()), fake_distance));
        VERIFY(_valid(result));
        break;
    }
    case eSightTypePosition:
    case eSightTypeFirePosition:
    {
        result = current_action().vector3d();
        VERIFY2(result.magnitude() < 100000.f, make_string("[%f][%f][%f]", VPUSH(current_action().vector3d())));
        VERIFY(_valid(current_action().vector3d()));
        break;
    }
    case eSightTypeObject:
    {
        result = object_position();
        VERIFY2(result.magnitude() < 100000.f, make_string("[%f][%f][%f]", VPUSH(result)));
        VERIFY(_valid(result));
        break;
    }
    case eSightTypeFireObject:
    {
        switch (current_action().state_fire_object())
        {
        case 0:
        {
            result = current_action().vector3d(); // object_position();
            VERIFY2(result.magnitude() < 100000.f, make_string("[%f][%f][%f]", VPUSH(result)));
            VERIFY(_valid(result));
            break;
        }
        case 1:
        {
            result = current_action().vector3d();
            VERIFY2(result.magnitude() < 100000.f, make_string("[%f][%f][%f]", VPUSH(result)));
            VERIFY(_valid(result));
            break;
        }
        default: NODEFAULT;
        }
        break;
    }
    case eSightTypeCover:
    {
        result.mad(object().Position(),
            Fvector().setHP(-object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch),
            fake_distance);
        VERIFY2(result.magnitude() < 100000.f,
            make_string("[%f][%f][%f] [%f][%f] [%f]", VPUSH(object().Position()),
                -object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch, fake_distance));
        VERIFY(_valid(result));
        break;
    }
    case eSightTypeSearch:
    {
        result.mad(object().Position(),
            Fvector().setHP(-object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch),
            fake_distance);
        VERIFY2(result.magnitude() < 100000.f,
            make_string("[%f][%f][%f] [%f][%f] [%f]", VPUSH(object().Position()),
                -object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch, fake_distance));
        VERIFY(_valid(result));
        break;
    }
    case eSightTypeLookOver:
    {
        result.mad(object().Position(),
            Fvector().setHP(-object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch),
            fake_distance);
        VERIFY2(result.magnitude() < 100000.f,
            make_string("[%f][%f][%f] [%f][%f] [%f]", VPUSH(object().Position()),
                -object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch, fake_distance));
        VERIFY(_valid(result));
        break;
    }
    case eSightTypeCoverLookOver:
    {
        result.mad(object().Position(),
            Fvector().setHP(-object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch),
            fake_distance);
        VERIFY2(result.magnitude() < 100000.f,
            make_string("[%f][%f][%f] [%f][%f] [%f]", VPUSH(object().Position()),
                -object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch, fake_distance));
        VERIFY(_valid(result));
        break;
    }
    case eSightTypeAnimationDirection:
    {
        result.mad(object().Position(),
            Fvector().setHP(-object().movement().m_body.current.yaw, -object().movement().m_body.current.pitch),
            fake_distance);
        VERIFY2(result.magnitude() < 100000.f,
            make_string("[%f][%f][%f] [%f][%f] [%f]", VPUSH(object().Position()),
                -object().movement().m_head.current.yaw, -object().movement().m_head.current.pitch, fake_distance));
        VERIFY(_valid(result));
        break;
    }
    default: NODEFAULT;
    }

    VERIFY2(result.magnitude() < 100000.f, make_string("[%f][%f][%f] [%f][%f] [%f]", VPUSH(result)));
    VERIFY(_valid(result));
    return (result);
}

namespace
{
float xr_lerp(float low, float high, float value)
{
    float result;
    if (low > high)
    {
        result = low - value;
        std::swap(low, high);
    }
    else
        result = low + value;
    ;

    if (result >= high)
        return (high);

    if (result <= low)
        return (low);

    return (result);
}
}

Fvector CSightManager::head_angles() const
{
    SBoneRotation const& head = object().movement().m_head;
    SBoneRotation const& body = object().movement().m_body;
    return Fvector().set(angle_normalize_signed(-(head.current.pitch - body.current.pitch)),
        angle_normalize_signed(-(head.current.yaw - body.current.yaw)),
        angle_normalize_signed(head.current.roll - body.current.roll));
}

void CSightManager::process_action(float const time_delta)
{
    VERIFY(_valid(time_delta));
    VERIFY(_valid(g_sight->shares_rate));

    Fvector const& factors = current_action().use_torso_look() ? g_sight->aiming_shares : g_sight->free_shares;
    VERIFY(_valid(factors));
    //	if ( object().cName() == "level_prefix_stalker" ) {
    //		Msg							("[%6d][%6d] [%f] + [%f] = [%f] ([%f])",  Device.dwFrame, Device.dwTimeGlobal,
    // m_current.m_head.m_factor,		g_sight->shares_rate*time_delta,		xr_lerp ( m_current.m_head.m_factor,
    // factors.x,
    // g_sight->shares_rate*time_delta ), factors.x );
    //		Msg							("[%6d][%6d] [%f] + [%f] = [%f] ([%f])",  Device.dwFrame, Device.dwTimeGlobal,
    // m_current.m_shoulder.m_factor,	g_sight->shares_rate*time_delta,		xr_lerp ( m_current.m_shoulder.m_factor,
    // factors.y, g_sight->shares_rate*time_delta ), factors.y );
    //		Msg							("[%6d][%6d] [%f] + [%f] = [%f] ([%f])",  Device.dwFrame, Device.dwTimeGlobal,
    // m_current.m_spine.m_factor,	g_sight->shares_rate*time_delta,		xr_lerp ( m_current.m_spine.m_factor,
    // factors.z,
    // g_sight->shares_rate*time_delta ), factors.z );
    //	}

    VERIFY(_valid(m_current.m_head.m_factor));
    m_current.m_head.m_factor = xr_lerp(m_current.m_head.m_factor, factors.x, g_sight->shares_rate * time_delta);
    VERIFY(_valid(m_current.m_head.m_factor));

    VERIFY(_valid(m_current.m_shoulder.m_factor));
    m_current.m_shoulder.m_factor =
        xr_lerp(m_current.m_shoulder.m_factor, factors.y, g_sight->shares_rate * time_delta);
    VERIFY(_valid(m_current.m_shoulder.m_factor));

    VERIFY(_valid(m_current.m_spine.m_factor));
    m_current.m_spine.m_factor = xr_lerp(m_current.m_spine.m_factor, factors.z, g_sight->shares_rate * time_delta);
    VERIFY(_valid(m_current.m_spine.m_factor));

    Fvector const angles = head_angles();
    lead_with_head(time_delta);

    // What he looks at may pass behind his back: the shown look goes round by the front.
    const float look = barrel::over_shoulder(angles.y, m_look);
    const float step = g_sight->swings_at * time_delta;
    m_look = time_delta > 0.f ? m_look + clampr(look - m_look, -step, step) : look;

    const float chest = m_current.m_spine.m_factor + m_current.m_shoulder.m_factor;
    const float in_spine = chest > EPS_L ? m_current.m_spine.m_factor / chest : .5f;
    const barrel::Bend bend =
        barrel::bend({m_look, angles.x}, chest, m_current.m_head.m_factor, m_arms.turn(), m_lead);
    m_current.m_head.m_rotation.setXYZ(bend.neck.pitch, bend.neck.heading, angles.z * m_current.m_head.m_factor);
    m_current.m_shoulder.m_rotation.setXYZ(bend.chest.pitch * (1.f - in_spine), bend.chest.heading * (1.f - in_spine),
        angles.z * m_current.m_shoulder.m_factor);
    m_current.m_spine.m_rotation.setXYZ(
        bend.chest.pitch * in_spine, bend.chest.heading * in_spine, angles.z * m_current.m_spine.m_factor);
}

// The eyes are at the target before the chest: the head goes ahead of a turn by what the turn is slow by, and rests on the
// weapon when only a little of it is left.
void CSightManager::lead_with_head(float const time_delta)
{
    const float most = g_sight->leads_most;

    barrel::Angles wanted;
    if (!m_arms.staged())
    {
        SBoneRotation const& head = object().movement().m_head;
        const auto past = [most](float angle) {
            return clampr(angle, -most, most) - clampr(angle, -g_ai_aim_min_angle, g_ai_aim_min_angle);
        };
        wanted.heading = past(-angle_normalize_signed(head.target.yaw - head.current.yaw));
        wanted.pitch = past(-angle_normalize_signed(head.target.pitch - head.current.pitch));
    }
    const float share = springs::share(g_sight->leads_rate, time_delta);
    m_lead.heading += (wanted.heading - m_lead.heading) * share;
    m_lead.pitch += (wanted.pitch - m_lead.pitch) * share;
}

void CSightManager::compute_aiming(float const time_delta, float const angular_speed)
{
    switch (m_aiming_type)
    {
    case aiming_none:
    {
        process_action(time_delta);
        return;
    }
    case aiming_weapon:
    {
        if (!enabled())
            return;

        if (current_action().sight_type() == SightManager::eSightTypeAnimationDirection)
        {
            m_target.m_spine.m_rotation = Fidentity;
            m_target.m_shoulder.m_rotation = Fidentity;
            m_target.m_head.m_rotation = Fidentity;
            break;
        }

        if (!object().best_weapon())
        {
            m_target.m_spine.m_rotation = Fidentity;
            m_target.m_shoulder.m_rotation = Fidentity;
            m_target.m_head.m_rotation = Fidentity;
            break;
        }

        VERIFY(m_animation_id.size());
        VERIFY(m_animation_frame != animation_frame_none);

        VERIFY(object().best_weapon());
        VERIFY(smart_cast<CWeapon const*>(object().best_weapon()));
        VERIFY(_valid(aiming_position()));
        aimers::weapon aimer(&object(), m_animation_id.c_str(), m_animation_frame == animation_frame_start,
            aiming_position(), m_bones->turned[0], m_bones->turned[1], m_bones->weapon[0], m_bones->weapon[2],
            *smart_cast<CWeapon const*>(object().best_weapon()));

        m_target.m_spine.m_rotation = aimer.get_bone(0);
        m_target.m_shoulder.m_rotation = aimer.get_bone(1);
        m_target.m_head.m_rotation = Fidentity;

        if (object().animation().bone_turns_weigh_by() == poses::LayerWeight::Constant)
        {
            if (!fis_zero(time_delta))
                slerp_rotations(time_delta, angular_speed);

            break;
        }

        m_current.m_head.m_rotation = m_target.m_head.m_rotation;
        m_current.m_shoulder.m_rotation = m_target.m_shoulder.m_rotation;
        m_current.m_spine.m_rotation = m_target.m_spine.m_rotation;

        break;
    }
    case aiming_head:
    {
        if (!enabled())
            return;

        if (current_action().sight_type() == SightManager::eSightTypeAnimationDirection)
        {
            m_target.m_spine.m_rotation = Fidentity;
            m_target.m_shoulder.m_rotation = Fidentity;
            m_target.m_head.m_rotation = Fidentity;
            break;
        }

        VERIFY(m_animation_id.size());
        VERIFY(m_animation_frame != animation_frame_none);
        VERIFY(_valid(aiming_position()));
        aimers::bone<3> aimer(&object(), m_animation_id.c_str(), m_animation_frame == animation_frame_start,
            aiming_position(), m_bones->turned);

        m_target.m_spine.m_rotation = aimer.get_bone(0);
        m_target.m_shoulder.m_rotation = aimer.get_bone(1);
        m_target.m_head.m_rotation = aimer.get_bone(2);

        if (object().animation().bone_turns_weigh_by() == poses::LayerWeight::Constant)
        {
            if (!fis_zero(time_delta))
            {
                if (m_object->animation_movement())
                    slerp_rotations(time_delta,
                        m_object->animation_movement()->IsBlending() ? g_sight->scene_speed : angular_speed);
            }

            break;
        }

        m_current.m_head.m_rotation = m_target.m_head.m_rotation;
        m_current.m_shoulder.m_rotation = m_target.m_shoulder.m_rotation;
        m_current.m_spine.m_rotation = m_target.m_spine.m_rotation;

        break;
    }
    default: NODEFAULT;
    }
}

static void slerp_rotations(float const time_delta, float const angular_speed, Fmatrix& current, Fmatrix const& target)
{
    VERIFY(!fis_zero(time_delta));
    VERIFY(!fis_zero(angular_speed));

    Fquaternion left;
    left.set(current);

    Fquaternion right;
    right.set(target);

    Fquaternion left_inversed;
    left_inversed.inverse(left);

    Fquaternion difference;
    difference.mul(right, left_inversed);

    Fvector axe;
    float angle;
    difference.get_axis_angle(axe, angle);

    if (fis_zero(angle))
    {
        current = target;
        return;
    }

    float const test_angle = clampr(_abs(angle), EPS_L, PI);
    float speed = angular_speed;
    float const test_speed = g_sight->slows_from;
    float const min_speed = g_sight->slowest;
    if (angular_speed > test_speed)
    {
        if (test_angle < test_speed)
        {
            speed = test_angle;
            if ((speed < angular_speed) && (speed < min_speed))
                speed = min_speed;
        }
    }

    float const factor = clampr(time_delta / (angle / speed), 0.f, 1.f);
    if (fsimilar(1.f, factor))
    {
        current = target;
        return;
    }

    Fquaternion result;
    result.slerp(left, right, factor);

    current.rotation(result);
}

void CSightManager::slerp_rotations(float const time_delta, float const angular_speed)
{
    ::slerp_rotations(time_delta, angular_speed, m_current.m_spine.m_rotation, m_target.m_spine.m_rotation);
    ::slerp_rotations(time_delta, angular_speed, m_current.m_shoulder.m_rotation, m_target.m_shoulder.m_rotation);
    ::slerp_rotations(time_delta, angular_speed, m_current.m_head.m_rotation, m_target.m_head.m_rotation);
}

void CSightManager::adjust_orientation()
{
    m_current.m_spine.m_rotation = Fidentity;
    m_current.m_shoulder.m_rotation = Fidentity;
    m_current.m_head.m_rotation = Fidentity;

    m_target.m_spine.m_rotation = Fidentity;
    m_target.m_shoulder.m_rotation = Fidentity;
    m_target.m_head.m_rotation = Fidentity;

    SBoneRotation& body = object().movement().m_body;
    object().XFORM().getXYZ(body.current.pitch, body.current.yaw, body.current.roll);
    body.current.pitch *= -1.f;
    body.current.yaw *= -1.f;
    body.current.roll = 0.f;
    body.target = body.current;

    SBoneRotation& head = object().movement().m_head;
    head.current = body.current;
    head.target = head.current;

    m_arms.reset();
    m_look = 0.f;
    m_lead = {};
}

void CSightManager::enable(bool const value)
{
    if (value == m_enabled)
        return;

    m_enabled = value;
    //	Msg					("[%d][%s] sight_enabled[%c]", Device.dwTimeGlobal, object().cName().c_str(), value ? '+' :
    //'-');

    if (!m_enabled)
        return;

    if (!object().animation_movement())
        return;

    adjust_orientation();
}

void CSightManager::glance(u16 object, u32 ms)
{
    m_glance_object = object;
    m_glance_until = ms ? Device.dwTimeGlobal + ms : 0;
}

Fvector2 CSightManager::glance_angles()
{
    if (m_glance_until && Device.dwTimeGlobal >= m_glance_until)
        m_glance_object = u16(-1);
    // Who aims looks where he aims.
    if (m_glance_object == u16(-1) || m_aiming_type != aiming_none)
        return {0.f, 0.f};
    const auto* target = smart_cast<const CGameObject*>(Level().Objects.net_Find(m_glance_object));
    if (!target)
    {
        m_glance_object = u16(-1);
        return {0.f, 0.f};
    }

    Fvector to;
    if (const auto* person = smart_cast<const CAI_Stalker*>(target))
        to = person->eye_matrix.c;
    else if (const auto* actor = smart_cast<const CActor*>(target))
        to.set(actor->Position()).add(Fvector().set(0.f, actor->CurrentHeight, 0.f));
    else
        target->Center(to);
    to.sub(object().eye_matrix.c);
    if (to.square_magnitude() < EPS_L)
        return {m_glance_yaw, m_glance_pitch};

    float heading, pitch;
    to.getHP(heading, pitch);
    float yaw = angle_normalize_signed(heading - object().XFORM().k.getH());
    // Somebody right behind him is looked at over the shoulder he has begun with.
    if (_abs(yaw) > PI - g_sight->behind_within && yaw * m_glance_yaw < 0.f)
        yaw = -yaw;

    const Fvector turned = m_enabled ? head_angles() : Fvector().set(0.f, 0.f, 0.f);
    const GlanceRules& rules = *m_glance_rules;
    return {clampr(yaw, -rules.yaw, rules.yaw) - turned.y, clampr(pitch, -rules.pitch, rules.pitch) - turned.x};
}

void CSightManager::update_glance(float time_delta)
{
    if (m_glance_object == u16(-1) && !glancing())
        return;
    if (object().Position().distance_to_sqr(Device.vCameraPosition) > _sqr(m_glance_rules->far_m))
    {
        m_glance_yaw = m_glance_pitch = 0.f;
        return;
    }
    const Fvector2 angles = glance_angles();
    const float step = m_glance_rules->speed * time_delta;
    m_glance_yaw += clampr(angles.x - m_glance_yaw, -step, step);
    m_glance_pitch += clampr(angles.y - m_glance_pitch, -step, step);
}

void CSightManager::add_glance(Fmatrix (&turns)[3]) const
{
    for (size_t bone = 0; bone < std::size(turns); ++bone)
    {
        const float share = m_glance_rules->shares[bone];
        Fmatrix turn;
        turn.setXYZ(m_glance_pitch * share, m_glance_yaw * share, 0.f);
        turns[bone].mulA_43(turn);
    }
}
