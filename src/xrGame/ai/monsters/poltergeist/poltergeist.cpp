#include "StdAfx.h"
#include "poltergeist.h"
#include "PhysicsShellHolder.h"
#include "ai_debug.h"
#include "detail_path_manager.h"
#include "ai/monsters/monster_velocity_space.h"
#include "Level.h"
#include "drives/hover_drive.h"
#include "drives/walk_drive.h"
#include "level_debug.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"
#include "ai/monsters/control_path_builder_base.h"
#include "xrPhysics/PhysicsShell.h"
#include "Actor.h"
#include "actor_memory.h"
#include "visual_memory_manager.h"
#include "ActorEffector.h"
#include "ActorCondition.h"

void SetActorVisibility(u16 who, float value);

CPoltergeist::CPoltergeist() : inherited("poltergeist")
{
    invisible_vel.set(0.1f, 0.1f);

    m_flame = nullptr;
    m_tele = nullptr;
    m_actor_ignore = false;
}

CPoltergeist::~CPoltergeist()
{
    remove_pp_effector();

    xr_delete(m_flame);
    xr_delete(m_tele);
}

void CPoltergeist::Load(LPCSTR section)
{
    inherited::Load(section);

    invisible_vel.set(pSettings->r_float(section, "Velocity_Invisible_Linear"),
        pSettings->r_float(section, "Velocity_Invisible_Angular"));
    movement().detail().add_velocity(MonsterMovement::eVelocityParameterInvisible,
        CDetailPathManager::STravelParams(invisible_vel.linear, invisible_vel.angular));

    m_hover = drive_of<HoverDrive>();

    m_fly_around_level = READ_IF_EXISTS(pSettings, r_float, section, "detection_fly_around_level", 5.f);
    m_fly_around_distance = READ_IF_EXISTS(pSettings, r_float, section, "detection_fly_around_distance", 15.f);

    m_fly_around_change_direction_time =
        READ_IF_EXISTS(pSettings, r_float, section, "detection_fly_around_change_direction_time", 7);

    LPCSTR polter_type = pSettings->r_string(section, "type");

    if (xr_strcmp(polter_type, "flamer") == 0)
    {
        m_flame = xr_new<CPolterFlame>(this);
        m_flame->load(section);
    }
    else
    {
        m_tele = xr_new<CPolterTele>(this);
        m_tele->load(section);
    }

    m_detection_pp_effector_name = READ_IF_EXISTS(pSettings, r_string, section, "detection_pp_effector_name", "");
    m_detection_near_range_factor = READ_IF_EXISTS(pSettings, r_float, section, "detection_near_range_factor", 2.f);
    m_detection_far_range_factor = READ_IF_EXISTS(pSettings, r_float, section, "detection_far_range_factor", 1.f);
    m_detection_speed_factor = READ_IF_EXISTS(pSettings, r_float, section, "detection_speed_factor", 1.f);
    m_detection_loose_speed = READ_IF_EXISTS(pSettings, r_float, section, "detection_loose_speed", 5.f);
    m_detection_far_range = READ_IF_EXISTS(pSettings, r_float, section, "detection_far_range", 20.f);
    m_detection_success_level = READ_IF_EXISTS(pSettings, r_float, section, "detection_success_level", 4.f);
    m_detection_max_level = READ_IF_EXISTS(pSettings, r_float, section, "detection_max_level", 100.f);

    m_current_detection_level = 0;
    m_last_detection_time = 0;
    m_detection_pp_type_index = 0;

}

float CPoltergeist::get_post_process_factor() const
{
    float factor = m_current_detection_level / m_detection_success_level;
    clamp(factor, 0.f, 1.f);
    return factor;
}

bool CPoltergeist::check_work_condition() const { return g_Alive() && Actor() && Actor()->g_Alive(); }
void CPoltergeist::remove_pp_effector()
{
    if (m_detection_pp_type_index != 0 && Actor())
    {
        RemoveEffector(Actor(), m_detection_pp_type_index);
        m_detection_pp_type_index = 0;
    }
}

void CPoltergeist::update_detection()
{
    if (!check_work_condition())
    {
        remove_pp_effector();
        return;
    }

    //-------------------------------------------------------------------
    // calculate detection level and turn on/off post processing effect
    //-------------------------------------------------------------------
    Fvector const actor_pos = Actor()->Position();
    float const dist2actor = actor_pos.distance_to(Position());

    float const time_passed_sec = float(Device.dwTimeGlobal - m_last_detection_time) / 1000.f;
    m_last_detection_time = Device.dwTimeGlobal;

    if (!get_actor_ignore() && time_passed_sec > 0.f && time_passed_sec < 2.f && dist2actor < get_detection_far_range())
    {
        float const relative_range = dist2actor / get_detection_far_range();
        float const range_factor = relative_range * get_detection_far_range_factor() +
            (1.f - relative_range) * get_detection_near_range_factor();

        float const speed_factor = get_detection_speed_factor();
        float const raw_speed = m_last_actor_pos.distance_to(actor_pos) / time_passed_sec;

        float const speed = powf(1.f + raw_speed, speed_factor) - 1.f;

        float const actor_psy_immunity = Actor()->conditions().GetHitImmunity(ALife::eHitTypeTelepatic);
        m_current_detection_level += time_passed_sec * 0.03f * actor_psy_immunity * range_factor * speed;
    }

    m_current_detection_level -= time_passed_sec * get_detection_loose_speed();
    m_current_detection_level = (m_current_detection_level < 0) ? 0.f : m_current_detection_level;

    if (m_current_detection_level > m_detection_max_level)
        m_current_detection_level = m_detection_max_level;

    if (time_passed_sec != 0.f)
        m_last_actor_pos = actor_pos;

    SetActorVisibility(ID(), get_post_process_factor());

    if (m_current_detection_level > 0.01f && m_detection_pp_effector_name && m_detection_pp_effector_name[0])
    {
        if (!m_detection_pp_type_index)
        {
            for (m_detection_pp_type_index = (u32)effPoltergeistTeleDetectStartEffect;
                 Actor()->Cameras().GetPPEffector((EEffectorPPType)m_detection_pp_type_index);
                 ++m_detection_pp_type_index)
            {
                ;
            }

            AddEffector(Actor(), m_detection_pp_type_index, m_detection_pp_effector_name,
                MakeDelegate<&CPoltergeist::get_post_process_factor>(this));
        }
    }
    else if (m_detection_pp_type_index != 0)
    {
        RemoveEffector(Actor(), m_detection_pp_type_index);
        m_detection_pp_type_index = 0;
    }
}

bool CPoltergeist::detected_enemy() { return get_current_detection_level() > m_fly_around_level; }
void CPoltergeist::reload(LPCSTR section)
{
    inherited::reload(section);
    Energy::reload(section, "Invisible_");
}

void CPoltergeist::reinit()
{
    inherited::reinit();
    Energy::reinit();

    Energy::set_auto_activate();
    Energy::set_auto_deactivate();
    Energy::enable();
    m_actor_ignore = false;

    // start hidden
    state_invisible = true;
    setVisible(false);
    if (m_hover)
        move_by(*m_hover);

    DisableHide();
}

void CPoltergeist::Hide()
{
    if (state_invisible)
        return;

    state_invisible = true;
    setVisible(false);

    if (m_hover)
        move_by(*m_hover);

    ability()->on_hide();
}

void CPoltergeist::Show()
{
    if (!state_invisible)
        return;

    state_invisible = false;

    setVisible(TRUE);

    com_man().seq_run(anim().get_motion_id(eAnimMiscAction_00));

    if (WalkDrive* const walk = drive_of<WalkDrive>())
        move_by(*walk);

    ability()->on_show();
}

void CPoltergeist::UpdateCL()
{
    update_detection();
    inherited::UpdateCL();

    ability()->update_frame();

    if (Actor()->memory().visual().visible_now(this) && Actor()->Position().distance_to(Position()) < 85.f)
    {
        MakeMeCrow();
    }
}

void CPoltergeist::ForceFinalAnimation()
{
    if (state_invisible)
        anim().SetCurAnim(eAnimMiscAction_01);
}

void CPoltergeist::shedule_Update(u32 dt)
{
    if (!check_work_condition())
    {
        remove_pp_effector();
    }

    inherited::shedule_Update(dt);
    CTelekinesis::schedule_update();
    Energy::schedule_update();

    ability()->update_schedule();
}

bool CPoltergeist::net_Spawn(CSE_Abstract* DC)
{
    if (!inherited::net_Spawn(DC))
        return (FALSE);
    // спаунится нивидимым
    setVisible(false);
    ability()->on_hide();

    IKinematics* kinematics = smart_cast<IKinematics*>(Visual());
    if (kinematics)
    {
        m_light.create(IRender_Light::POINT, cNameSect_str());
        m_light.main.bone = kinematics->LL_BoneID("bip01_head");
        m_light.follow(*this, true);
        m_light.set(true);
    }

    return (TRUE);
}

void CPoltergeist::net_Destroy()
{
    inherited::net_Destroy();
    CTelekinesis::deactivate();
    Energy::disable();

    ability()->on_destroy();
    m_light.destroy();
}

void CPoltergeist::Die(IGameObject* who)
{
    if (m_tele)
    {
        if (state_invisible)
        {
            setVisible(true);

            if (PPhysicsShell())
            {
                Fmatrix M;
                M.set(XFORM());
                M.translate_over(ground());
                PPhysicsShell()->SetTransform(M, mh_unspecified);
            }
            else
                Position() = ground();
        }
    }

    m_light.set(false);

    inherited::Die(who);
    CTelekinesis::deactivate();
    Energy::disable();

    ability()->on_die();
}

void CPoltergeist::Hit(SHit* pHDS)
{
    ability()->on_hit(pHDS);

    if (pHDS->who == Actor())
    {
        m_current_detection_level = m_detection_max_level;
    }

    inherited::Hit(pHDS);
}

Fvector CPoltergeist::ground() const { return &drive() == m_hover ? m_hover->ground() : Position(); }

float CPoltergeist::height_ahead() const { return m_hover ? m_hover->height_ahead() : 0.f; }

void CPoltergeist::on_activate()
{
    if (m_disable_hide)
        return;

    Hide();
    if (m_hover)
        m_hover->sink();
}

void CPoltergeist::on_deactivate()
{
    if (m_disable_hide)
        return;

    Show();
}

float CPoltergeist::get_detection_near_range_factor()
{
    return override_if_debug("detection_near_range_factor", m_detection_near_range_factor);
}

float CPoltergeist::get_detection_far_range_factor()
{
    return override_if_debug("detection_far_range_factor", m_detection_far_range_factor);
}

float CPoltergeist::get_detection_speed_factor()
{
    return override_if_debug("detection_speed_factor", m_detection_speed_factor);
}

float CPoltergeist::get_detection_loose_speed()
{
    return override_if_debug("detection_loose_speed", m_detection_loose_speed);
}

float CPoltergeist::get_detection_far_range()
{
    return override_if_debug("detection_far_range", m_detection_far_range);
}

float CPoltergeist::get_detection_success_level()
{
    return override_if_debug("detection_success_level", m_detection_success_level);
}

#ifdef DEBUG
CBaseMonster::SDebugInfo CPoltergeist::show_debug_info()
{
    CBaseMonster::SDebugInfo info = inherited::show_debug_info();
    if (!info.active)
        return CBaseMonster::SDebugInfo();

    string128 text;
    xr_sprintf(text, "Invisibility Value = [%f]", Energy::get_value());
    DBG().text(this).add_item(text, info.x, info.y += info.delta_y, info.color);
    DBG().text(this).add_item(
        "---------------------------------------", info.x, info.y += info.delta_y, info.delimiter_color);

    return CBaseMonster::SDebugInfo();
}
#endif
