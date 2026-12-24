#include "StdAfx.h"
#include "step_manager.h"
#include "CustomMonster.h"
#include "Include/xrRender/Kinematics.h"
#include "Level.h"
#include "GamePersistent.h"
#include "material_manager.h"
#include "IKLimbsController.h"
#include "CharacterPhysicsSupport.h"
#include "PHMovementControl.h"
#include "surface_fx.h"
#include "surface_trace.h"
#include "xrPhysics/ph_ice.h"
#include "da_water_impact.h"
#include "da_water_actor.h"

#ifdef DEBUG
BOOL debug_step_info = FALSE;
BOOL debug_step_info_load = FALSE;
#endif

namespace
{
// The wake's strength with the leg's immersion: a leg in ankle-deep water displaces a fraction
// of what a shin-deep one does. Immersion is measured from the SOLE, which on these skeletons
// sits about a decimetre under the foot bone - the bone itself rides above the surface for
// most of a stride through shin-deep water, and measuring there fed the wake only in the
// instants a bone dipped under, at stance speed. Full strength at this immersion.
constexpr float wake_sole_below_bone = 0.10f;
constexpr float wake_depth_full = 0.30f;
// A foot slower than this through the water is standing on the bed; faster than this in one
// frame it was teleported, and the jump is not a stride.
constexpr float wake_speed_min = 0.15f;
constexpr float wake_jump_max = 1.5f;

// How far above and under the bone of a foot its surface is looked for: water stands over the sole.
constexpr float foot_reach = 0.5f;
} // namespace

CStepManager::CStepManager() {}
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

    if (!pSettings->section_exist(anim_section))
    {
#ifdef DEBUG
        Msg("! no step_params section for :%s section :s", m_object->cName().c_str(), section);
#endif
        return;
    }
    VERIFY((m_legs_count >= MIN_LEGS_COUNT) && (m_legs_count <= MAX_LEGS_COUNT));

    SStepParam param;
    param.step[0].time = 0.1f; // avoid warning

    LPCSTR anim_name, val;
    string16 cur_elem;

    IKinematicsAnimated* skeleton_animated = smart_cast<IKinematicsAnimated*>(m_object->Visual());

    VERIFY3(skeleton_animated, "object is not animated", m_object->cNameVisual().c_str());
#ifdef DEBUG
    if (debug_step_info_load)
        Msg("loading step_params for object :%s, visual: %s, section: %s, step_params section: %s  ",
            m_object->cName().c_str(), m_object->cNameVisual().c_str(), section, anim_section);
#endif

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
#ifdef DEBUG

            IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(m_object->Visual());
            VERIFY(KA);

            Msg("! (CStepManager::reload) no anim :%s object:%s, visual: %s, step_params section: %s ", anim_name,
                m_object->cName().c_str(), m_object->cNameVisual().c_str(), anim_section);

#endif
            continue;
        }
#ifdef DEBUG
        if (debug_step_info_load)
        {
            IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(m_object->Visual());
            VERIFY(KA);
            std::pair<LPCSTR, LPCSTR> anim_name = KA->LL_MotionDefName_dbg(motion_id);
            Msg("step_params loaded for object :%s, visual: %s, motion: %s, anim set: %s  ", m_object->cName().c_str(),
                m_object->cNameVisual().c_str(), anim_name.first, anim_name.second);
        }
#endif
        m_steps_map.insert_or_assign(motion_id, param);
    }

#ifdef DEBUG
    if (m_steps_map.empty())
        Msg("! no steps info loaded for :%s, section :s, step_params section: %s ", m_object->cName().c_str(), section,
            anim_section);
#endif
    // reload foot bones
    for (u32 i = 0; i < MAX_LEGS_COUNT; i++)
        m_foot_bones[i] = BI_NONE;
    reload_foot_bones();

    m_time_anim_started = 0;
    m_blend = {};
}

void CStepManager::on_animation_start(MotionID motion_id, const BlendRef& blend)
{
    m_blend = blend;
    if (!m_blend)
        return;

    if (m_object->character_ik_controller())
        m_object->character_ik_controller()->PlayLegs(blend);

    m_time_anim_started = Device.dwTimeGlobal;

    // искать текущую анимацию в STEPS_MAP
    STEPS_MAP_IT it = m_steps_map.find(motion_id);
    if (it == m_steps_map.end())
    {
#ifdef DEBUG
        if (debug_step_info)
        {
            IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(m_object->Visual());
            VERIFY(KA);
            std::pair<LPCSTR, LPCSTR> anim_name = KA->LL_MotionDefName_dbg(motion_id);
            Msg("! no step_params found for object :%s, visual: %s, motion: %s, anim set: %s  ",
                m_object->cName().c_str(), m_object->cNameVisual().c_str(), anim_name.first, anim_name.second);
        }
#endif
        m_step_info.disable = true;
        return;
    }

    m_step_info.disable = false;
    m_step_info.params = it->second;
    m_step_info.cur_cycle = 1; // all cycles are 1-based

    for (u32 i = 0; i < m_legs_count; i++)
    {
        m_step_info.activity[i].handled = false;
        m_step_info.activity[i].cycle = m_step_info.cur_cycle;
    }

    VERIFY(m_blend);
}

void CStepManager::update(bool b_hud_view)
{
    if (m_step_info.disable)
        return;
    if (!m_blend)
        return;

    float dist_sqr = m_object->Position().distance_to_sqr(Device.vCameraPosition);

    // Continuous wake: a foot pushing through water disturbs it for as long as it keeps
    // moving, so this is fed EVERY frame - env::Water::Wake refreshes the slot the emitter
    // already owns rather than taking a new one - and not once per step event like the ring below.
    // It runs only while a stepping animation is playing, which is what "moving" means here.
    UpdateWaterWake(dist_sqr);

    // получить параметры шага
    SStepParam& step = m_step_info.params;
    u32 cur_time = Device.dwTimeGlobal;

    // время одного цикла анимации
    float cycle_anim_time = get_blend_time() / step.cycles;

    // пройти по всем ногам и проверить время
    for (u32 i = 0; i < m_legs_count; i++)
    {
        // если событие уже обработано для этой ноги, то skip
        if (m_step_info.activity[i].handled && (m_step_info.activity[i].cycle == m_step_info.cur_cycle))
            continue;

        // вычислить смещённое время шага в соответствии с параметрами анимации ходьбы
        u32 offset_time = m_time_anim_started +
            u32(1000 * (cycle_anim_time * (m_step_info.cur_cycle - 1) + cycle_anim_time * step.step[i].time));
        if (offset_time <= cur_time)
        {
            if (is_on_ground())
                surface_fx::submit(foot_contact(ELegType(i), step.step[i].power, b_hud_view));

            // Play Camera FXs
            event_on_step();

            // обновить поле handle
            m_step_info.activity[i].handled = true;
            m_step_info.activity[i].cycle = m_step_info.cur_cycle;
        }
    }

    // определить текущий цикл
    if (m_step_info.cur_cycle < step.cycles)
        m_step_info.cur_cycle = 1 + u8(float(cur_time - m_time_anim_started) / (1000.f * cycle_anim_time));

    // если анимация циклическая...
    u32 time_anim_end = m_time_anim_started + u32(get_blend_time() * 1000); // время завершения работы анимации
    if (!m_blend->stop_at_end && (time_anim_end < cur_time))
    {
        m_time_anim_started = time_anim_end;
        m_step_info.cur_cycle = 1;

        for (u32 i = 0; i < m_legs_count; i++)
        {
            m_step_info.activity[i].handled = false;
            m_step_info.activity[i].cycle = m_step_info.cur_cycle;
        }
    }
}

void CStepManager::UpdateWaterWake(float dist_sqr)
{
    const auto& wcfg = da_water_impact_cfg();
    if (!wcfg.enabled || !g_pGamePersistent)
        return;
    if (dist_sqr >= wcfg.ring_distance * wcfg.ring_distance)
        return;

    // The baked map only: this runs per frame per body, so it has to stay a table lookup.
    const env::WaterMap& water = *env::frame().water.map;
    if (!water.Valid())
        return;

    // Each foot's OWN velocity through the water, by finite difference on its bone: the planted
    // foot pushes nothing, the one swinging through shin-deep water is what makes the wake, and
    // the trough the sim holds goes as the square of that speed. Smoothed over a twentieth of
    // a second against the animation's frame steps - no longer, or the swing is over before
    // the estimate has caught up with it.
    const u32 now = Device.dwTimeGlobal;
    if (now == m_wake_time)
        return; // the same millisecond: nothing to difference
    const float dt = m_wake_time ? float(now - m_wake_time) * 0.001f : 0.f;
    m_wake_time = now;
    const float k = 1.f - expf(-dt * 20.f);
    const auto& acfg = da_water_actor_cfg();
    for (u32 i = 0; i < m_legs_count; ++i)
    {
        const Fvector foot = get_foot_position(ELegType(i));
        Fvector2 v{};
        if (dt > 0.f && dt < 0.5f)
        {
            const float dx = foot.x - m_wake_foot[i].x;
            const float dz = foot.z - m_wake_foot[i].z;
            if (dx * dx + dz * dz < wake_jump_max * wake_jump_max)
                v.set(dx / dt, dz / dt);
        }
        m_wake_foot[i] = foot;
        m_wake_vel[i].x += (v.x - m_wake_vel[i].x) * k;
        m_wake_vel[i].y += (v.y - m_wake_vel[i].y) * k;
        if (m_wake_vel[i].square_magnitude() < wake_speed_min * wake_speed_min)
            continue;

        float surface, bed;
        if (!water.At(foot, surface, bed))
            continue;
        // Confirmed against the column, so a walk through a cellar under the pond outside does
        // not stir that pond. Probed just under the sheet rather than at the sole: in ankle-deep
        // water the sole sits on the bed, and a ray born on the bed only finds the bed.
        Fvector probe = foot;
        probe.y = _min(foot.y, surface - 0.02f);
        if (!water.ColumnAt(probe, surface, bed))
            continue;
        const float immersion = surface - (foot.y - wake_sole_below_bone);
        if (immersion <= 0.02f)
            continue; // the foot is out of the water, swinging over it
        // A frozen surface carries no wake (the ice is drawn by water.ps from the same keys).
        if (water.IceAt(probe) > 0.5f)
            continue;
        Fvector at = foot;
        at.y = surface;
        const float wet = clampr(immersion / wake_depth_full, 0.f, 1.f);
        g_pGamePersistent->Environment().water.Wake(at, acfg.wake_radius, acfg.wake_strength * wet, m_wake_vel[i], (u32(m_object->ID()) << 2) | i);
    }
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

    // проверка на соответсвие
    int count = 0;
    for (u32 i = 0; i < MAX_LEGS_COUNT; i++)
        if (m_foot_bones[i] != BI_NONE)
            count++;

    VERIFY(count == m_legs_count);
}

float CStepManager::get_blend_time() { return (m_blend->timeTotal / m_blend->speed); }
SurfaceContact CStepManager::foot_contact(ELegType leg, float power, bool own)
{
    CMaterialManager& material = m_object->material();
    SurfaceContact contact;
    contact.kind = SurfaceContact::Kind::Step;
    contact.own = own;
    contact.object = m_object->ID();
    contact.material = material.self_material_idx();
    contact.power = power;
    contact.point = get_foot_position(leg);

    const CCustomMonster* const creature = m_object->cast_custom_monster();
    const Fvector up = creature ? creature->drive().frame().up : Fvector{0.f, 1.f, 0.f};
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
