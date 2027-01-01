#include "StdAfx.h"
#include "place/searchlight.h"
#include "xrEngine/LightAnimLibrary.h"
#include "creature/script_entity_action.h"
#include "alife/xrServer_Objects_ALife.h"
#include "Include/xrRender/Kinematics.h"
#include "xrEngine/game_object_space.h"
#include "base/ai_monster_space.h"
#include "object/GameObject.h"
#include "creature/script_abstract_action.h"
#include "object/script_entity.h"
#include "creature/script_object_action.h"
#include "creature/script_watch_action.h"
#include "xrEngine/ObjectRef.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_Abstract.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\level_lamps.ltx
struct Searchlight
{
    float turns;

    void Read(const Tuning::Section& in) { in(turns, "turns", 0.f); }
};
const Tuning::Table<Searchlight> g_searchlight{"engine_searchlight"};
} // namespace

void CProjector::Aim()
{
    float delta_yaw = angle_difference(_start.yaw, _current.yaw);
    if (angle_normalize_signed(_start.yaw - _current.yaw) > 0)
        delta_yaw = -delta_yaw;

    m_turn.turn(*Visual()->dcast_PKinematics(), -_current.pitch, delta_yaw);
}

bool CProjector::net_Spawn(CSE_Abstract* DC)
{
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeObjectProjector* slight = smart_cast<CSE_ALifeObjectProjector*>(e);
    R_ASSERT(slight);

    if (!inherited::net_Spawn(DC))
        return (FALSE);

    R_ASSERT(Visual() && smart_cast<IKinematics*>(Visual()));

    IKinematics* K = smart_cast<IKinematics*>(Visual());
    CInifile* pUserData = K->LL_UserData();
    R_ASSERT3(pUserData, "Empty Projector user data!", slight->get_visual());
    IRender_Light& light = m_light.create(IRender_Light::SPOT);
    m_light.main.bone = K->LL_BoneID(pUserData->r_string("projector_definition", "guide_bone"));
    m_light.set_bulb();
    m_light.follow(*this, true);
    VERIFY(m_light.main.bone != BI_NONE);
    bone_x.id = K->LL_BoneID(pUserData->r_string("projector_definition", "rotation_bone_x"));
    VERIFY(bone_x.id != BI_NONE);
    bone_y.id = K->LL_BoneID(pUserData->r_string("projector_definition", "rotation_bone_y"));
    VERIFY(bone_y.id != BI_NONE);
    const Fcolor color = pUserData->r_fcolor("projector_definition", "color");
    if (const CLAItem* track = LALib.FindItem(pUserData->r_string("projector_definition", "color_animator")))
        m_light.set_color(track, color.intensity());
    else
        m_light.set_color(color);
    light.set_shadow(true);
    m_light.set_range(pUserData->r_float("projector_definition", "range"));
    light.set_cone(deg2rad(pUserData->r_float("projector_definition", "spot_angle")));
    light.set_texture(pUserData->r_string("projector_definition", "spot_texture"));

    setVisible(TRUE);
    setEnabled(TRUE);

    m_light.set(true);

    //////////////////////////////////////////////////////////////////////////
    Direction().getHP(_current.yaw, _current.pitch);
    _start = _target = _current;
    m_turn.declare(*K, bone_x.id, bone_y.id);
    Aim();

    //////////////////////////////////////////////////////////////////////////

    return TRUE;
}

void CProjector::UpdateCL()
{
    inherited::UpdateCL();

    // Update searchlight
    angle_lerp(_current.yaw, _target.yaw, bone_x.velocity, Device.fTimeDelta);
    angle_lerp(_current.pitch, _target.pitch, bone_y.velocity, Device.fTimeDelta);
    Aim();
}

bool CProjector::UsedAI_Locations() { return (FALSE); }
bool CProjector::bfAssignWatch(CScriptEntityAction* tpEntityAction)
{
    if (!inherited::bfAssignWatch(tpEntityAction))
        return (false);

    CScriptWatchAction& l_tWatchAction = tpEntityAction->m_tWatchAction;

    if (l_tWatchAction.m_tpObjectToWatch.lost())
    {
        l_tWatchAction.m_bCompleted = true;
        return false;
    }

    (!l_tWatchAction.m_tpObjectToWatch) ? SetTarget(l_tWatchAction.m_tTargetPoint) :
                                          SetTarget(l_tWatchAction.m_tpObjectToWatch->Position());

    float delta_yaw = angle_difference(_current.yaw, _target.yaw);
    float delta_pitch = angle_difference(_current.pitch, _target.pitch);

    bone_x.velocity = l_tWatchAction.vel_bone_x;
    const float time = fis_zero(bone_x.velocity) ? 0.f : delta_yaw / bone_x.velocity;
    bone_y.velocity = (fis_zero(time, EPS_L) ? l_tWatchAction.vel_bone_y : delta_pitch / time);

    return false == (l_tWatchAction.m_bCompleted = ((delta_yaw < EPS_L) && (delta_pitch < EPS_L)));
}

bool CProjector::bfAssignObject(CScriptEntityAction* tpEntityAction)
{
    if (!inherited::bfAssignObject(tpEntityAction))
        return (false);

    CScriptObjectAction& l_tObjectAction = tpEntityAction->m_tObjectAction;

    if (l_tObjectAction.m_tGoalType == MonsterSpace::eObjectActionTurnOn)
        m_light.set(true);
    else if (l_tObjectAction.m_tGoalType == MonsterSpace::eObjectActionTurnOff)
        m_light.set(false);

    return (true);
}

void CProjector::SetTarget(const Fvector& target_pos)
{
    const float turns = deg2rad(g_searchlight->turns);
    float th, tp;
    Fvector().sub(target_pos, Position()).getHP(th, tp);

    float delta_h;
    delta_h = angle_difference(th, _start.yaw);

    if (angle_normalize_signed(th - _start.yaw) > 0)
        delta_h = -delta_h;
    clamp(delta_h, -turns, turns);

    _target.yaw = angle_normalize(_start.yaw + delta_h);

    clamp(tp, -turns, turns);
    _target.pitch = tp;
}

Fvector CProjector::GetCurrentDirection() { return (Fvector().setHP(_current.yaw, _current.pitch)); }
