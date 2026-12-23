#include "StdAfx.h"
#include "ParticlesObject.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "Level.h"
#include "GamePersistent.h"
#include "xrPhysics/ph_ice.h"
#include "PhysicsGamePars.h"

#include "xrPhysics/PhysicsExternalCommon.h"
#include "PHSoundPlayer.h"
#include "PhysicsShellHolder.h"
#include "xrPhysics/PHCommander.h"
#include "xrPhysics/MathUtils.h"
#include "da_water_impact.h"
#include "da_water_actor.h"
#include "xrPhysics/IPHWorld.h"

#include "xrPhysics/PHReqComparer.h"

#include "Include/xrRender/FactoryPtr.h"
#include "Include/xrRender/WallMarkArray.h"
//#ifdef	DEBUG

//#endif
///////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////
static const float PARTICLE_EFFECT_DIST = 70.f;
static const float SOUND_EFFECT_DIST = 70.f;
const float mass_limit =
    10000.f; // some conventional value used as evaluative param (there is no code restriction on mass)
//////////////////////////////////////////////////////////////////////////////////
static const float SQUARE_PARTICLE_EFFECT_DIST = PARTICLE_EFFECT_DIST * PARTICLE_EFFECT_DIST;
static const float SQUARE_SOUND_EFFECT_DIST = SOUND_EFFECT_DIST * SOUND_EFFECT_DIST;
class CPHParticlesPlayCall : public CPHAction
{
    LPCSTR ps_name;

protected:
    Fvector m_position;
    Fvector m_direction;

public:
    CPHParticlesPlayCall(const Fvector& position, const Fvector& direction, LPCSTR psn)
        : ps_name(psn), m_position(position), m_direction(direction)
    {
    }
    void run() override
    {
        CParticlesObject* ps = CParticlesObject::Create(ps_name, TRUE);

        Fmatrix pos;
        Fvector zero_vel = {0.f, 0.f, 0.f};
        pos.k.set(m_direction);
        Fvector::generate_orthonormal_basis(pos.k, pos.j, pos.i);
        pos.c.set(m_position);

        ps->UpdateParent(pos, zero_vel);
        GamePersistent().ps_schedule_play(ps);
    };
    bool obsolete() const override { return false; }
};
static const float minimal_plane_distance_between_liquid_particles = 0.2f;
class CPHLiquidParticlesPlayCall : public CPHParticlesPlayCall, public CPHReqComparerV
{
    u32 remove_time;
    bool b_called;

public:
    CPHLiquidParticlesPlayCall(const Fvector& position, const Fvector& direction, LPCSTR psn)
        : CPHParticlesPlayCall(position, direction, psn), b_called(false)
    {
        static const u32 time_to_call_remove = 3000;
        remove_time = Device.dwTimeGlobal + time_to_call_remove;
    }
    const Fvector& position() const { return m_position; }
private:
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    void run() override
    {
        if (b_called)
            return;
        b_called = true;
        CPHParticlesPlayCall::run();
    }
    bool obsolete() const override { return Device.dwTimeGlobal > remove_time; }
};

class CPHLiquidParticlesCondition : public CPHCondition, public CPHReqComparerV
{
private:
    bool compare(const CPHReqComparerV* v) const override { return v->compare(this); }
    bool is_true() override { return true; }
    bool obsolete() const override { return false; }
};
class CPHFindLiquidParticlesComparer : public CPHReqComparerV
{
    Fvector m_position;

public:
    CPHFindLiquidParticlesComparer(const Fvector& position) : m_position(position) {}
private:
    virtual bool compare(const CPHReqComparerV* v) const { return v->compare(this); }
    bool compare(const CPHLiquidParticlesCondition* v) const override { return true; }
    bool compare(const CPHLiquidParticlesPlayCall* v) const override
    {
        VERIFY(v);

        Fvector disp = Fvector().sub(m_position, v->position());
        return disp.x * disp.x + disp.z * disp.z <
            (minimal_plane_distance_between_liquid_particles * minimal_plane_distance_between_liquid_particles);
    }
};

class CPHWallMarksCall : public CPHAction
{
    wm_shader pWallmarkShader;
    Fvector pos;
    CDB::TRI* T;

public:
    // CPHWallMarksCall(const Fvector &p,CDB::TRI* Tri,ref_shader s)
    CPHWallMarksCall(const Fvector& p, CDB::TRI* Tri, const wm_shader& s)
    {
        pWallmarkShader = s;
        pos.set(p);
        T = Tri;
    }
    void run() override
    {
        //добавить отметку на материале
        GEnv.Render->add_StaticWallmark(pWallmarkShader, pos, 0.09f, T, Level().ObjectSpace.GetStaticVerts());
    };
    bool obsolete() const override { return false; }
};

static void play_object(const SPHLevelContact& contact, SGameMtlPair* mtl_pair)
{
    VERIFY(mtl_pair);

    auto* phShell = static_cast<CPhysicsShellHolder*>(contact.body.holder);
    if (!phShell->m_pPhysicsShell && !phShell->character_physics_support() || phShell->getDestroy())
        return;

    if (CPHSoundPlayer* sp = phShell->ph_sound_player())
        sp->Play(mtl_pair, contact.point);
}

template <class Pars>
IC bool play_liquid_particle_criteria(const SPHLevelContact& contact)
{
    return contact.impact > Pars::vel_cret_particles ||
        !contact.body.character && contact.impact > Pars::vel_cret_particles / 4.f;
}

template <class Pars>
void play_particles(const SPHLevelContact& contact, const SGameMtl* static_mtl, LPCSTR ps_name)
{
    VERIFY(static_mtl);
    bool liquid = !!static_mtl->Flags.test(SGameMtl::flLiquid);

    bool play_liquid = liquid && play_liquid_particle_criteria<Pars>(contact);
    bool play_not_liquid = !liquid && contact.impact > Pars::vel_cret_particles;

    if (play_not_liquid)
        Level().ph_commander().add_call(
            xr_new<CPHOnesCondition>(), xr_new<CPHParticlesPlayCall>(contact.point, contact.normal, ps_name));
    else if (play_liquid)
    {
        CPHFindLiquidParticlesComparer find(contact.point);
        if (!Level().ph_commander().has_call(&find, &find))
            Level().ph_commander().add_call(xr_new<CPHLiquidParticlesCondition>(),
                xr_new<CPHLiquidParticlesPlayCall>(contact.point, contact.normal, ps_name));
    }
}

template <class Pars>
void TContactShotMark(const SPHLevelContact& contact)
{
    CDB::TRI* T = contact.triangle;
    const float vel_cret = contact.impact;
    const float square_cam_dist = contact.point.distance_to_sqr(Device.vCameraPosition);
    // Water the season's ice covers is a contact on the ice (ph_ice.h): its pair's sounds and marks, no ripple.
    const u16 tri_mtl = ph_contact_material(u16(T->material), &contact.point.x, contact.depth);
    const bool on_ice = tri_mtl != u16(T->material);
    SGameMtlPair* mtl_pair = GMLib.GetMaterialPairByIndices(tri_mtl, contact.body.material_idx);
    if (mtl_pair)
    {
        // Ripples: a body landing in water (a liquid material) or on a rain puddle spreads
        // a ring, its radius growing with the impact. Characters make theirs per footstep
        // (step_manager.cpp), not per capsule contact; Environment::water_hit folds the
        // burst of contacts of one landing into one ring.
        {
            const auto& wcfg = da_water_impact_cfg();
            extern int ps_e_wind_dbg;
            if (wcfg.enabled && !contact.body.character && !on_ice && vel_cret > wcfg.ring_object_threshold &&
                square_cam_dist < wcfg.ring_distance * wcfg.ring_distance)
            {
                Fvector surface;
                const bool water = da_water_surface(contact.point, int(T->material), 1.f, surface);
                // wind_dbg: every body impact near the camera, so a missing ring can be
                // read as "not water here" or "too soft" instead of guessed.
                if (ps_e_wind_dbg && square_cam_dist < 225.f)
                    Msg("* [water] body contact vel=%.1f water=%d at (%.0f, %.0f, %.0f)", vel_cret, water ? 1 : 0,
                        contact.point.x, contact.point.y, contact.point.z);
                if (water)
                {
                    const float k = clampr(vel_cret / wcfg.ring_object_velocity, 0.f, 1.f);
                    g_pGamePersistent->Environment().water_hit(surface,
                        wcfg.ring_radius_object_min + (wcfg.ring_radius_object_max - wcfg.ring_radius_object_min) * k,
                        CEnvironment::EWaterHit::ring);
                    // Something broke the surface: the ring is the disturbance, this is
                    // the water it threw. Deferred through the commander like every other
                    // particle here - this runs inside the contact callback - and through
                    // the liquid comparer, so one landing's burst of contacts yields one
                    // splash. It stands on the surface: the contact is against the bed,
                    // which in a deep pond is metres down.
                    const auto& acfg = da_water_actor_cfg();
                    // The name is owned by the static config, so the raw pointer the call
                    // keeps outlives it - the same contract the material pairs rely on.
                    LPCSTR splash = (k > 0.5f ? acfg.ps_entry_big : acfg.ps_entry).c_str();
                    CPHFindLiquidParticlesComparer find(surface);
                    if (!Level().ph_commander().has_call(&find, &find))
                        Level().ph_commander().add_call(xr_new<CPHLiquidParticlesCondition>(),
                            xr_new<CPHLiquidParticlesPlayCall>(surface, Fvector{0.f, 1.f, 0.f}, splash));
                }
            }
        }
        if (vel_cret > Pars::vel_cret_wallmark && !mtl_pair->CollideMarks->empty())
        {
            wm_shader WallmarkShader = mtl_pair->CollideMarks->GenerateWallmark();
            Level().ph_commander().add_call(
                xr_new<CPHOnesCondition>(), xr_new<CPHWallMarksCall>(contact.point, T, WallmarkShader));
        }
        if (square_cam_dist < SQUARE_SOUND_EFFECT_DIST)
        {
            SGameMtl* static_mtl = GMLib.GetMaterialByIdx(tri_mtl);
            VERIFY(static_mtl);
            if (!static_mtl->Flags.test(SGameMtl::flPassable))
            {
                if (vel_cret > Pars::vel_cret_sound)
                {
                    if (!mtl_pair->CollideSounds.empty())
                    {
                        float volume = collide_volume_min +
                            vel_cret * (collide_volume_max - collide_volume_min) /
                                (_sqrt(mass_limit) * default_l_limit - Pars::vel_cret_sound);
                        ref_sound& randSound =
                            mtl_pair->CollideSounds[Random.randI(mtl_pair->CollideSounds.size())];
                        Fvector position = contact.point;
                        randSound.play_no_feedback(nullptr, 0, 0, &position, &volume);
                    }
                }
            }
            else
            {
                if (contact.body.holder && !mtl_pair->CollideSounds.empty())
                    play_object(contact, mtl_pair);
            }
        }
        if (square_cam_dist < SQUARE_PARTICLE_EFFECT_DIST && !mtl_pair->CollideParticles.empty())
        {
            SGameMtl* static_mtl = GMLib.GetMaterialByIdx(tri_mtl);
            VERIFY(static_mtl);
            LPCSTR ps_name = mtl_pair->CollideParticles[::Random.randI(0, mtl_pair->CollideParticles.size())].c_str();
            play_particles<Pars>(contact, static_mtl, ps_name);
        }
    }
}

ContactCallbackFun* ContactShotMark = &TContactShotMark<EffectPars>;
ContactCallbackFun* CharacterContactShotMark = &TContactShotMark<CharacterEffectPars>;
