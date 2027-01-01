////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_crow.cpp
//	Created 	: 13.05.2002
//  Modified 	: 13.05.2002
//	Author		: Dmitriy Iassenev
//	Description : AI Behaviour for monster "Crow"
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "xrPhysics/PhysicsShell.h"
#include "creature/ai/crow/ai_crow.h"
#include "object/carried_sounds.h"
#include "object/Level.h"
#include "Include/xrRender/RenderVisual.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "player/Actor.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrEngine/game_object_space.h"
#include "object/script_game_object.h"
#include "base/Hit.h"
#include "object/PhysicsShellHolder.h"
#include "xrNav/FlightBody.h"
#include "alife/xrServer_Object_Base.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\crow.ltx
struct CrowData
{
    // A motion of the crow's own model and of another one that has no such.
    using Motion = std::array<shared_str, 2>;

    shared_str idle_sound;
    Motion struck, falls, lands, flies, glides, sits;
    float still_turn;
    float full_turn_at; // radians
    float turn_time, steepest, level_within, level_time, bank_by_turn;
    float perch_range, perch_startle_distance;
    int perches_once_in;
    Fvector2 perches_for; // seconds
    Fvector2 goal_wavers;
    float falls_until, hit_lighter, half_height;
    float fov, range;

    void Read(const Tuning::Section& in)
    {
        in(idle_sound, "idle_sound");
        in(struck, "struck");
        in(falls, "falls");
        in(lands, "lands");
        in(flies, "flies");
        in(glides, "glides");
        in(sits, "sits");
        in(still_turn, "still_turn");
        in(full_turn_at, "full_turn_at", EPS);
        in(turn_time, "turn_time");
        in(steepest, "steepest");
        in(level_within, "level_within");
        in(level_time, "level_time");
        in(bank_by_turn, "bank_by_turn");
        in(perch_range, "perch_range");
        in(perch_startle_distance, "perch_startle_distance");
        in(perches_once_in, "perches_once_in", 1);
        in(perches_for, "perches_for", 0.f, type_max<float>);
        in(goal_wavers, "goal_wavers", -1.f, 1.f);
        in(falls_until, "falls_until");
        in(hit_lighter, "hit_lighter", EPS);
        in(half_height, "half_height");
        in(fov, "fov");
        in(range, "range");
        full_turn_at = deg2rad(full_turn_at);
    }
};
const Tuning::Table<CrowData> g_crow{"engine_crow"};
} // namespace

float CAI_Crow::ffGetFov() const { return g_crow->fov; }
float CAI_Crow::ffGetRange() const { return g_crow->range; }

bool CAI_Crow::SAnim::Load(IKinematicsAnimated* visual, cpcstr prefix, cpcstr prefix2)
{
    const MotionID& M = visual->ID_Cycle_Safe(prefix);
    if (M)
        m_Animations.push_back(M);
    else
    {
        const MotionID& M2 = visual->ID_Cycle_Safe(prefix2);
        if (M2)
            m_Animations.push_back(M2);
    }
    for (int i = 0; (i < MAX_ANIM_COUNT) && (m_Animations.size() < MAX_ANIM_COUNT); ++i)
    {
        string128 sh_anim;
        xr_sprintf(sh_anim, "%s_%d", prefix, i);
        const MotionID& M = visual->ID_Cycle_Safe(sh_anim);
        if (M)
            m_Animations.push_back(M);
        else
        {
            xr_sprintf(sh_anim, "%s_%d", prefix2, i);
            const MotionID& M2 = visual->ID_Cycle_Safe(sh_anim);

            if (M2)
                m_Animations.push_back(M2);
        }
    }
    return !m_Animations.empty();
}

void CAI_Crow::SSound::Load(LPCSTR prefix)
{
    if (GEnv.Sound->exists(prefix))
    {
        m_Sounds.push_back(ref_sound());
        m_Sounds.back().create(prefix, st_Effect, sg_SourceType);
    }
    for (int i = 0; (i < MAX_SND_COUNT) && (m_Sounds.size() < MAX_SND_COUNT); ++i)
    {
        string64 name;
        xr_sprintf(name, "%s_%d", prefix, i);
        if (GEnv.Sound->exists(name))
        {
            m_Sounds.push_back(ref_sound());
            m_Sounds.back().create(name, st_Effect, sg_SourceType);
        }
    }
    R_ASSERT(m_Sounds.size());
}

void CAI_Crow::SSound::Unload()
{
    for (auto& sound : m_Sounds)
        sound.destroy();
}

void cb_OnHitEndPlaying(CBlend* B) { ((CAI_Crow*)B->CallbackParam)->OnHitEndPlaying(B); }
void CAI_Crow::OnHitEndPlaying(CBlend* /**B**/) { bPlayDeathIdle = true; }
CAI_Crow::CAI_Crow() { init(); }
CAI_Crow::~CAI_Crow()
{
    // removing all data no more being neded
    m_Sounds.m_idle.Unload();
}

void CAI_Crow::init()
{
    st_current = eUndef;
    st_target = eFlyIdle;
    fGoalChangeDeltaMin = fGoalChangeDeltaMax = fGoalChangeTime = 0.f;
    fMinHeight = fMaxHeight = 0.f;
    vVarGoal.set(0.f, 0.f, 0.f);
    vVarGoalMin.set(0.f, 0.f, 0.f);
    vVarGoalMax.set(0.f, 0.f, 0.f);
    fIdleSoundDeltaMin = fIdleSoundDeltaMax = fIdleSoundTime = 0.f;
    bPlayDeathIdle = false;
    o_workload_frame = 0;
    o_workload_rframe = 0;
}

void CAI_Crow::Load(LPCSTR section)
{
    inherited::Load(section);
    //////////////////////////////////////////////////////////////////////////
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
    {
        self->GetSpatialData().type &= ~STYPE_VISIBLEFORAI;
        self->GetSpatialData().type &= ~STYPE_REACTTOSOUND;
    }
    //////////////////////////////////////////////////////////////////////////

    // sounds
    m_Sounds.m_idle.Load(g_crow->idle_sound.c_str());
    // play defaut

    // It holds its height by wings that beat in a climb and glides down, always at its pace.
    const float slowest = pSettings->r_float(section, "speed_min");
    const float turns =
        (pSettings->r_float(section, "angular_speed_min") + pSettings->r_float(section, "angular_speed_max")) / 2.f;
    Nav::FlightModel& model = m_flight.body.model;
    model.fastest = (slowest + pSettings->r_float(section, "speed_max")) / 2.f;
    model.slowest = slowest;
    model.thrust = model.brake = model.weight = Nav::FlightModel::gravity;
    model.turn = {.still = g_crow->still_turn * turns};
    model.full_turn_at = g_crow->full_turn_at;
    model.turn_time = g_crow->turn_time;
    model.climb = {.still = turns};
    model.steepest = g_crow->steepest;
    model.level_within = g_crow->level_within;
    model.level_time = g_crow->level_time;
    model.bank_by_turn = g_crow->bank_by_turn;
    m_perch_range = pSettings->read_if_exists<float>(section, "perch_range", g_crow->perch_range);
    m_startled_at = pSettings->read_if_exists<float>(section, "perch_startle_distance", g_crow->perch_startle_distance);
    fGoalChangeDeltaMin = pSettings->r_float(section, "goal_change_delta_min");
    fGoalChangeDeltaMax = pSettings->r_float(section, "goal_change_delta_max");
    fMinHeight = pSettings->r_float(section, "min_height");
    fMaxHeight = pSettings->r_float(section, "max_height");
    vVarGoal = pSettings->r_fvector3(section, "goal_variability");
    vVarGoalMin.set(pSettings->r_float(section, "goal_variability_x_min"),
        pSettings->r_float(section, "goal_variability_y_min"),
        pSettings->r_float(section, "goal_variability_z_min"));
    vVarGoalMax.set(pSettings->r_float(section, "goal_variability_x_max"),
        pSettings->r_float(section, "goal_variability_y_max"),
        pSettings->r_float(section, "goal_variability_z_max"));
    fIdleSoundDeltaMin = pSettings->r_float(section, "idle_sound_delta_min");
    fIdleSoundDeltaMax = pSettings->r_float(section, "idle_sound_delta_max");
    fIdleSoundTime = Random.randF(fIdleSoundDeltaMin, fIdleSoundDeltaMax);
}

bool CAI_Crow::net_Spawn(CSE_Abstract* DC)
{
    BOOL R = inherited::net_Spawn(DC);
    setVisible(TRUE);
    setEnabled(TRUE);

    // animations
    IKinematicsAnimated* M = smart_cast<IKinematicsAnimated*>(Visual());
    R_ASSERT(M);
    const auto load = [M](SAnim& motions, const CrowData::Motion& names) {
        const bool has = motions.Load(M, names[0].c_str(), names[1].c_str());
        R_ASSERT2(has, names[0].c_str());
    };
    load(m_Anims.m_death, g_crow->struck);
    load(m_Anims.m_death_dead, g_crow->lands);
    load(m_Anims.m_death_idle, g_crow->falls);
    load(m_Anims.m_fly, g_crow->flies);
    load(m_Anims.m_idle, g_crow->glides);
    m_Anims.m_sit.Load(M, g_crow->sits[0].c_str(), g_crow->sits[1].c_str());

    o_workload_frame = 0;
    o_workload_rframe = 0;

    if (GetfHealth() > 0)
    {
        st_current = ECrowStates::eFlyIdle;
        st_target = ECrowStates::eFlyIdle;

        float heading, pitch, bank;
        XFORM().getHPB(heading, pitch, bank);
        m_flight.body.place(Position(), heading, 0.f, m_flight.body.model.fastest);
        m_flight.begin({Radius(), Radius() * g_crow->half_height}, true);
        m_perch_time = 0.f;
        fGoalChangeTime = 0.f;

        // disable UpdateCL, enable only on HIT
        processing_deactivate();
    }
    else
    {
        st_current = ECrowStates::eDeathFall;
        st_target = ECrowStates::eDeathDead;

        // Crow is already dead, need to enable physics
        processing_activate();
        CreateSkeleton();
    }

    return R;
}

void CAI_Crow::net_Destroy()
{
    inherited::net_Destroy();
    m_flight.end();

    m_Anims.m_death.m_Animations.clear();
    m_Anims.m_death_dead.m_Animations.clear();
    m_Anims.m_death_idle.m_Animations.clear();
    m_Anims.m_fly.m_Animations.clear();
    m_Anims.m_idle.m_Animations.clear();
    m_Anims.m_sit.m_Animations.clear();
}

// crow update
void CAI_Crow::switch2_FlyUp() { smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(m_Anims.m_fly.GetRandom()); }
void CAI_Crow::switch2_FlyIdle() { smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(m_Anims.m_idle.GetRandom()); }
void CAI_Crow::switch2_Sit() { smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(m_Anims.m_sit.GetRandom()); }
void CAI_Crow::switch2_DeathDead()
{
    // AI need to pickup this
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
        self->GetSpatialData().type |= STYPE_VISIBLEFORAI;
    //
    smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(m_Anims.m_death_dead.GetRandom());
}
void CAI_Crow::switch2_DeathFall()
{
    smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(m_Anims.m_death.GetRandom(), TRUE, cb_OnHitEndPlaying, this);
}

void CAI_Crow::state_Flying(float fdt)
{
    m_flight.move(fdt);
    const auto [position, hpb] = m_flight.pose();
    XFORM().setHPB(hpb.x, hpb.y, hpb.z);
    Position().set(position);
}

// Its wings beat as it climbs and are still as it glides.
CAI_Crow::ECrowStates CAI_Crow::motion_of_flight() const
{
    if (m_flight.sits())
        return eSit;
    return m_flight.glides() ? eFlyIdle : eFlyUp;
}

void CAI_Crow::choose_goal(const float dt)
{
    if (m_perch_time > 0.f)
    {
        m_perch_time -= dt;
        if (m_perch_time > 0.f && Actor()->Position().distance_to(Position()) > m_startled_at)
            return;
        m_perch_time = 0.f;
        fGoalChangeTime = 0.f;
    }

    // At random times, change the direction (goal) of the plane
    if (fGoalChangeTime <= 0)
    {
        fGoalChangeTime += Random.randF(g_crow->goal_wavers.x, g_crow->goal_wavers.y) *
            Random.randF(fGoalChangeDeltaMin, fGoalChangeDeltaMax);
        Fvector vP = Actor()->Position();
        if (!m_Anims.m_sit.m_Animations.empty() && !Random.randI(g_crow->perches_once_in) &&
            m_flight.perch(vP, m_perch_range))
        {
            m_perch_time = Random.randF(g_crow->perches_for.x, g_crow->perches_for.y);
            return;
        }
        vP.y += Random.randF(fMinHeight, fMaxHeight);
        Fvector goal;
        goal.x = vP.x + vVarGoal.x * Random.randF(vVarGoalMin.x, vVarGoalMax.x);
        goal.y = vP.y + vVarGoal.y * Random.randF(vVarGoalMin.y, vVarGoalMax.y);
        goal.z = vP.z + vVarGoal.z * Random.randF(vVarGoalMin.z, vVarGoalMax.z);
        m_flight.go_to({.place = goal, .end_speed = m_flight.body.model.fastest});
    }
    fGoalChangeTime -= dt;
}

void CAI_Crow::state_DeathFall()
{
    if (m_pPhysicsShell)
    {
        Fvector velocity;
        m_pPhysicsShell->get_LinearVel(velocity);
        if (velocity.y > g_crow->falls_until)
            st_target = eDeathDead;
    }
    else
        st_target = eDeathDead;

    if (bPlayDeathIdle)
    {
        smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(m_Anims.m_death_idle.GetRandom());
        bPlayDeathIdle = false;
    }
}

void CAI_Crow::Die(IGameObject* who)
{
    inherited::Die(who);
    m_flight.end();
    processing_activate(); // enable UpdateCL for dead crows - especially for physics support
    // and do it especially before Creating physics shell or it definitely throws processing enable/disable calls:
    // underflow
    CreateSkeleton();

    const CGameObject* who_object = smart_cast<const CGameObject*>(who);
    if (const auto& listener = callback(GameObject::eDeath))
        listener(lua_game_object(), who_object ? who_object->lua_game_object() : nullptr);
};
void CAI_Crow::UpdateWorkload(float fdt)
{
    if (o_workload_frame == Device.dwFrame)
        return;
    o_workload_frame = Device.dwFrame;
    switch (st_current)
    {
    case eFlyIdle:
    case eFlyUp:
    case eSit: state_Flying(fdt); break;
    case eDeathFall: state_DeathFall(); break;
    default: break;
    }
}
void CAI_Crow::UpdateCL()
{
    inherited::UpdateCL();
    if (m_pPhysicsShell)
    {
        m_pPhysicsShell->Update();
        XFORM().set(m_pPhysicsShell->mXFORM);
    }
}
void CAI_Crow::renderable_Parts(SceneParts& parts)
{
    UpdateWorkload(Device.fTimeDelta * (Device.dwFrame - o_workload_frame));
    inherited::renderable_Parts(parts);
    o_workload_rframe = Device.dwFrame;
}
void CAI_Crow::shedule_Update(u32 DT)
{
    float fDT = float(DT) / 1000.F;
    spatial.type &= ~STYPE_VISIBLEFORAI;

    inherited::shedule_Update(DT);

    if (st_target != st_current)
    {
        switch (st_target)
        {
        case eFlyUp: switch2_FlyUp(); break;
        case eFlyIdle: switch2_FlyIdle(); break;
        case eSit: switch2_Sit(); break;
        case eDeathFall: switch2_DeathFall(); break;
        case eDeathDead: switch2_DeathDead(); break;
        default: break;
        }
        st_current = st_target;
    }

    if (st_current == eDeathFall)
        state_DeathFall();
    else if (flies())
    {
        // What has hit it may have it fall from here on.
        if (st_target == st_current)
            st_target = motion_of_flight();
        choose_goal(fDT);
        m_flight.turn(*this);
        // sounds
        if (fIdleSoundTime <= 0)
        {
            fIdleSoundTime = Random.randF(fIdleSoundDeltaMin, fIdleSoundDeltaMax);
            // if (st_current==eFlyIdle)
            ref_sound& caw = m_Sounds.m_idle.GetRandom();
            caw.play_at_pos(H_Root(), Position());
            carry_sound(caw, *this);
        }
        fIdleSoundTime -= fDT;
    }

    // work
    if (o_workload_rframe < (Device.dwFrame - 2))
        UpdateWorkload(fDT);

}

// Core events
void CAI_Crow::net_Export(NET_Packet& P) // export to server
{

    u8 flags = 0;
    P.w_float(GetfHealth());

    P.w_u32(Level().timeServer());
    P.w_u8(flags);

    P.w_vec3(Position());

    float yaw, pitch, bank;
    XFORM().getHPB(yaw, pitch, bank);

    P.w_float(yaw);

    P.w_float(yaw);
    P.w_float(pitch);
    P.w_float(0);

    P.w_u8(u8(g_Team()));
    P.w_u8(u8(g_Squad()));
    P.w_u8(u8(g_Group()));
}
//---------------------------------------------------------------------
//---------------------------------------------------------------------
void CAI_Crow::HitSignal(float /**HitAmount**/, Fvector& /**local_dir**/, IGameObject* who, s16 /**element**/)
{
    SetfHealth(0);
    // set_death_time		()	;
    if (eDeathDead != st_current)
    {
        //		if (first_time)	Die			(who);
        st_target = eDeathFall;
    }
    else
        smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(m_Anims.m_death_dead.GetRandom());
}
//---------------------------------------------------------------------
void CAI_Crow::HitImpulse(float /**amount**/, Fvector& /**vWorldDir**/, Fvector& /**vLocalDir**/) {}
//---------------------------------------------------------------------
void CAI_Crow::CreateSkeleton()
{
    m_pPhysicsShell = P_build_Shell(this, false, (BONE_P_MAP*)nullptr); // P_build_SimpleShell(this,0.3f,false);
    m_pPhysicsShell->SetMaterial(smart_cast<IKinematics*>(
        Visual())->LL_GetData(smart_cast<IKinematics*>(Visual())->LL_GetBoneRoot())
                                     .game_mtl_idx);
}

void CAI_Crow::Hit(SHit* pHDS)
{
    SHit HDS = *pHDS;
    HDS.impulse /= g_crow->hit_lighter;
    inherited::Hit(&HDS);

    const CGameObject* who_object = smart_cast<const CGameObject*>(pHDS->who);
    if (const auto& listener = callback(GameObject::eHit))
        listener(lua_game_object(), who_object ? who_object->lua_game_object() : nullptr);
}

bool CAI_Crow::UsedAI_Locations() { return (FALSE); }
void CAI_Crow::create_physic_shell()
{
    // do not delete!!!
}
