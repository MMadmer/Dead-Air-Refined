#include "StdAfx.h"
#include "player/step_manager.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/animation_blend.h"
#include "Include/xrRender/RenderVisual.h"
#include "xrCore/Animation/Gait.h"
#include "xrCore/Memory/Scratch.h"
#include "object/material_manager.h"
#include "object/surface_fx.h"
#include "object/surface_trace.h"
#include "xrPhysics/ph_ice.h"
#include "Common/world/BodyFrame.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\footsteps.ltx
struct FootstepsData
{
    float ground_within, whole_power_at, least_power;

    void Read(const Tuning::Section& in)
    {
        in(ground_within, "ground_within", EPS);
        in(whole_power_at, "whole_power_at", EPS);
        in(least_power, "least_power", 0.f, 1.f);
    }
};
const Tuning::Table<FootstepsData> g_footsteps{"engine_footsteps"};
} // namespace

CStepManager::CStepManager() { std::ranges::fill(m_foot_bones, BI_NONE); }
CStepManager::~CStepManager() {}
IFactoryObject* CStepManager::_construct()
{
    m_object = smart_cast<CEntityAlive*>(this);
    VERIFY(m_object);
    return (m_object);
}

void CStepManager::reload(LPCSTR section)
{
    m_legs_count = pSettings->r_u8(section, "LegsCount");
    LPCSTR anim_section = pSettings->r_string(section, "step_params");

    // The motions of another model have other numbers.
    m_steps_map.clear();
    m_clock.clear();
    m_waits_for_gait = false;
    std::ranges::fill(m_foot_bones, BI_NONE);

    if (!pSettings->section_exist(anim_section))
    {
        return;
    }
    VERIFY((m_legs_count >= MIN_LEGS_COUNT) && (m_legs_count <= MAX_LEGS_COUNT));

    SStepParam param;
    param.step[0].time = 0.1f; // avoid warning

    LPCSTR anim_name, val;
    string16 cur_elem;

    IKinematicsAnimated* skeleton_animated = smart_cast<IKinematicsAnimated*>(m_object->Visual());

    VERIFY3(skeleton_animated, "object is not animated", m_object->cNameVisual().c_str());

    for (u32 i = 0; pSettings->r_line(anim_section, i, &anim_name, &val); ++i)
    {
        _GetItem(val, 0, cur_elem);

        param.cycles = u8(atoi(cur_elem));
        R_ASSERT(param.cycles >= 1);

        for (u32 j = 0; j < m_legs_count; j++)
        {
            _GetItem(val, 1 + j * 2, cur_elem);
            param.step[j].time = float(atof(cur_elem));
            _GetItem(val, 1 + j * 2 + 1, cur_elem);
            param.step[j].power = float(atof(cur_elem));
            VERIFY(_valid(param.step[j].power));
        }

        MotionID motion_id = skeleton_animated->ID_Cycle_Safe(anim_name);
        if (!motion_id)
        {
            continue;
        }
        m_steps_map.insert_or_assign(motion_id, param);
    }

    reload_foot_bones();

    m_blend = {};
}

void CStepManager::on_animation_start(MotionID motion_id, const BlendRef& blend, const bool by_feet)
{
    // What the old motion has come to since it was looked at last.
    if (m_blend)
        m_clock.pass(m_blend->timeCurrent, m_blend->speed, Device.dwTimeGlobal);

    m_blend = blend;
    m_waits_for_gait = false;
    if (!m_blend)
    {
        m_clock.clear();
        return;
    }

    if (const auto params = m_steps_map.find(motion_id); params != m_steps_map.end())
    {
        begin_by(params->second);
        return;
    }

    m_clock.begin({}, 0.f, 0.f, m_blend->timeCurrent, m_blend->speed, Device.dwTimeGlobal);
    m_waits_for_gait = by_feet;
    ask_gait();
}

void CStepManager::begin_by(const SStepParam& params)
{
    const float cycle = m_blend->timeTotal / float(params.cycles);
    // The time of a clip comes to its last key and no further.
    const float last = _max(m_blend->last() - EPS_L, 0.f);

    const ScratchScope scratch;
    ScratchVector<StepClock::Moment> moments(scratch);
    for (u32 in_cycle = 0; in_cycle < params.cycles; ++in_cycle)
    {
        for (u32 leg = 0; leg < m_legs_count; ++leg)
        {
            const auto& step = params.step[leg];
            moments.push_back({_min((float(in_cycle) + step.time) * cycle, last), step.power, leg});
        }
    }
    m_clock.begin({moments.data(), moments.size()}, m_blend->stop_at_end ? 0.f : m_blend->last(), cycle, m_blend->timeCurrent,
        m_blend->speed, Device.dwTimeGlobal);
}

void CStepManager::ask_gait()
{
    if (!m_waits_for_gait || !m_blend)
        return;
    IRenderVisual* const visual = m_object->Visual();
    IKinematicsAnimated* const model = visual ? visual->dcast_PKinematicsAnimated() : nullptr;
    if (!model || !model->LL_Legs())
        return;
    const gait::Gait* const gait = model->LL_Gait(m_blend->motionID);
    if (!gait)
        return;
    m_waits_for_gait = false;
    if (gait->known())
        begin_by(*gait);
}

void CStepManager::begin_by(const gait::Gait& gait)
{
    const gait::Legs& legs = *m_object->Visual()->dcast_PKinematicsAnimated()->LL_Legs();
    const float power = clampr(gait.speed() * m_blend->speed / g_footsteps->whole_power_at, g_footsteps->least_power, 1.f);
    const float last = _max(m_blend->last() - EPS_L, 0.f);

    const ScratchScope scratch;
    ScratchVector<StepClock::Moment> moments(scratch);
    size_t steps = 1;
    for (u32 foot = 0; foot < gait.feet.size() && foot < legs.legs.size(); ++foot)
    {
        const std::optional<u32> leg = leg_of(legs.legs[foot]);
        if (!leg)
            continue;
        const xr_vector<float>& strikes = gait.feet[foot].strikes;
        steps = _max(steps, strikes.size());
        for (const float strike : strikes)
            moments.push_back({_min(strike, last), power, *leg});
    }
    m_clock.begin({moments.data(), moments.size()}, m_blend->stop_at_end ? 0.f : m_blend->last(),
        gait.seconds / float(steps), m_blend->timeCurrent, m_blend->speed, Device.dwTimeGlobal);
}

// The foot of the configuration that belongs to the leg: a bone of its sole or one that hangs on it.
std::optional<u32> CStepManager::leg_of(const gait::Leg& leg) const
{
    IKinematics* const model = m_object->Visual()->dcast_PKinematics();
    for (u32 i = 0; i < m_legs_count; ++i)
    {
        constexpr u32 farthest = 3;
        u16 bone = m_foot_bones[i];
        for (u32 up = 0; up < farthest && bone != BI_NONE; ++up)
        {
            if (bone == leg.foot || bone == leg.toe || bone == leg.calf)
                return i;
            bone = model->LL_GetData(bone).GetParentID();
        }
    }
    return {};
}

void CStepManager::update(bool b_hud_view)
{
    ask_gait();
    if (m_blend)
        m_clock.pass(m_blend->timeCurrent, m_blend->speed, Device.dwTimeGlobal);

    m_clock.tell(Device.dwTimeGlobal, [&](const u32 leg, const float power) {
        if (is_on_ground())
            surface_fx::submit(foot_contact(get_foot_position(ELegType(leg)), power, b_hud_view));

        // Play Camera FXs
        event_on_step();
    });
}

//////////////////////////////////////////////////////////////////////////
// Function for foot processing
//////////////////////////////////////////////////////////////////////////
Fvector CStepManager::get_foot_position(ELegType leg_type)
{
    R_ASSERT2(m_foot_bones[leg_type] != BI_NONE, "foot bone had not been set");

    IKinematics* pK = smart_cast<IKinematics*>(m_object->Visual());
    const Fmatrix& bone_transform = pK->LL_GetBoneInstance(m_foot_bones[leg_type]).mTransform;

    Fmatrix global_transform;
    global_transform.mul_43(m_object->XFORM(), bone_transform);

    return global_transform.c;
}

void CStepManager::load_foot_bones(CInifile::Sect& data)
{
    for (auto I = data.Data.cbegin(); I != data.Data.cend(); ++I)
    {
        const CInifile::Item& item = *I;

        u16 index = smart_cast<IKinematics*>(m_object->Visual())->LL_BoneID(item.second.c_str());
        VERIFY3(index != BI_NONE, "foot bone not found", item.second.c_str());

        if (xr_strcmp(item.first.c_str(), "front_left") == 0)
            m_foot_bones[eFrontLeft] = index;
        else if (xr_strcmp(item.first.c_str(), "front_right") == 0)
            m_foot_bones[eFrontRight] = index;
        else if (xr_strcmp(item.first.c_str(), "back_right") == 0)
            m_foot_bones[eBackRight] = index;
        else if (xr_strcmp(item.first.c_str(), "back_left") == 0)
            m_foot_bones[eBackLeft] = index;
    }
}

void CStepManager::reload_foot_bones()
{
    CInifile* ini = smart_cast<IKinematics*>(m_object->Visual())->LL_UserData();
    if (ini && ini->section_exist("foot_bones"))
    {
        load_foot_bones(ini->r_section("foot_bones"));
    }
    else
    {
        if (!pSettings->line_exist(m_object->cNameSect().c_str(), "foot_bones"))
            R_ASSERT2(false, "section [foot_bones] not found in monster user_data");
        load_foot_bones(pSettings->r_section(pSettings->r_string(m_object->cNameSect().c_str(), "foot_bones")));
    }

    VERIFY(std::ranges::count_if(m_foot_bones, [](const auto bone) { return bone != BI_NONE; }) == m_legs_count);
}

void CStepManager::StepAt(const Fvector& point, float power, bool own)
{
    surface_fx::submit(foot_contact(point, power, own));
}

SurfaceContact CStepManager::foot_contact(const Fvector& foot, float power, bool own)
{
    CMaterialManager& material = m_object->material();
    SurfaceContact contact;
    contact.kind = SurfaceContact::Kind::Step;
    contact.own = own;
    contact.object = m_object->ID();
    contact.material = material.self_material_idx();
    contact.power = power;
    contact.point = foot;

    const Fvector up = m_object->up();
    const float foot_reach = g_footsteps->ground_within;
    const Fvector from = Fvector().mad(contact.point, up, foot_reach);
    SurfaceHit hit;
    if (trace_surface(SurfaceTrace::Foot, from, Fvector().mul(up, -1.f), 2.f * foot_reach, m_object, hit))
    {
        contact.surface = hit.object ? hit.material : ph_contact_material(hit.material, &hit.point.x, 0.f);
        contact.point = hit.point;
        contact.normal = hit.normal;
    }
    else
        contact.surface = material.ground_material_idx(); // the foot hangs over an edge the body stands on
    return contact;
}
