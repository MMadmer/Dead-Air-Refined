#include "StdAfx.h"

#include "ParticlesObject.h"
#include "xrEngine/defines.h"
#include "Include/xrRender/RenderVisual.h"
#include "Include/xrRender/ParticleCustom.h"
#include "xrEngine/Render.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"

const Fvector zero_vel = {0.f, 0.f, 0.f};

CParticlesObject::CParticlesObject(LPCSTR p_name, BOOL bAutoRemove, bool destroy_on_game_load)
    : inherited(destroy_on_game_load)
{
    Init(p_name, IRender_Sector::INVALID_SECTOR_ID, bAutoRemove);
}

void CParticlesObject::Init(LPCSTR p_name, IRender_Sector::sector_id_t sector_id, BOOL bAutoRemove)
{
    m_bLooped = false;
    m_bStopping = false;
    m_bAutoRemove = bAutoRemove;
    float time_limit = 0.0f;

    if (!GEnv.isDedicatedServer)
    {
        // create visual
        renderable.visual = GEnv.Render->model_CreateParticles(p_name);
        // a name missing from particles.xr yields a null visual (mod data)
        IParticleCustom* V = renderable.visual ? smart_cast<IParticleCustom*>(renderable.visual) : nullptr;
        if (!V)
        {
            Msg("! Particle system '%s' was not created - not in particles.xr; the object stays without an effect",
                p_name ? p_name : "(unnamed)");
            time_limit = 1.0f;
        }
        else
            time_limit = V->GetTimeLimit();
    }
    else
    {
        time_limit = 1.0f;
    }

    if (time_limit > 0.f)
    {
        m_iLifeTime = iFloor(time_limit * 1000.f);
    }
    else
    {
        if (bAutoRemove)
        {
            R_ASSERT3(!m_bAutoRemove, "Can't set auto-remove flag for looped particle system.", p_name);
        }
        else
        {
            m_iLifeTime = 0;
            m_bLooped = true;
        }
    }

    // spatial
    spatial.type = 0;
    spatial.sector_id = sector_id;

    // sheduled
    shedule.t_min = 20;
    shedule.t_max = 50;
    shedule_register();

    dwLastTime = Device.dwTimeGlobal;
    mt_dt = 0;
}

//----------------------------------------------------
CParticlesObject::~CParticlesObject()
{
    VERIFY(0 == mt_dt);

    //	we do not need this since CPS_Instance does it
    //	shedule_unregister		();
}

void CParticlesObject::UpdateSpatial()
{
    if (GEnv.isDedicatedServer)
        return;

    // An object whose effect is not in particles.xr has no visual (see Init) and nothing to
    // place in the spatial database; it lives out its second and goes.
    if (!renderable.visual)
        return;
    // spatial	(+ workaround occasional bug inside particle-system)
    vis_data& vis = renderable.visual->getVisData();
    if (_valid(vis.sphere))
    {
        Fvector P;
        float R;
        renderable.xform.transform_tiny(P, vis.sphere.P);
        R = vis.sphere.R;
        if (0 == spatial.type)
        {
            // First 'valid' update - register
            spatial.type = STYPE_RENDERABLE;
            spatial.sphere.set(P, R);
            spatial_register();
        }
        else
        {
            BOOL bMove = FALSE;
            if (!P.similar(spatial.sphere.P, EPS_L * 10.f))
                bMove = TRUE;
            if (!fsimilar(R, spatial.sphere.R, 0.15f))
                bMove = TRUE;
            if (bMove)
            {
                spatial.sphere.set(P, R);
                spatial_move();
            }
        }
    }
}

const shared_str CParticlesObject::Name()
{
    if (GEnv.isDedicatedServer)
        return "";

    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    return V ? V->Name() : "";
}

//----------------------------------------------------
void CParticlesObject::Play(bool bHudMode)
{
    if (GEnv.isDedicatedServer)
        return;

    ScopeLock lock{ &render_lock };
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    if (!V)
        return;
    if (bHudMode)
        V->SetHudMode(bHudMode);

    V->Play();
    dwLastTime = Device.dwTimeGlobal - 33ul;
    mt_dt = 0;
    PerformAllTheWork(0);
    m_bStopping = false;
}

void CParticlesObject::play_at_pos(const Fvector& pos, BOOL xform)
{
    if (GEnv.isDedicatedServer)
        return;

    ScopeLock lock{ &render_lock };
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    if (!V)
        return;
    Fmatrix m;
    m.translate(pos);
    m_source = pos;
    m_source_known = true;
    V->UpdateParent(m, zero_vel, xform);
    V->Play();
    dwLastTime = Device.dwTimeGlobal - 33ul;
    mt_dt = 0;
    PerformAllTheWork(0);
    m_bStopping = false;
}

void CParticlesObject::Stop(BOOL bDefferedStop)
{
    if (GEnv.isDedicatedServer)
        return;

    ScopeLock lock{ &render_lock };
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    if (!V)
        return;
    V->Stop(bDefferedStop);
    m_bStopping = true;
}

void CParticlesObject::shedule_Update(u32 _dt)
{
    inherited::shedule_Update(_dt);

    if (GEnv.isDedicatedServer)
        return;

    // Update
    if (m_bDead)
        return;
    ScopeLock lock{ &render_lock };
    u32 dt = Device.dwTimeGlobal - dwLastTime;
    if (dt)
    {
        // Claimed before the update, see renderable_Render.
        dwLastTime = Device.dwTimeGlobal;
        if (false)
        { //.psDeviceFlags.test(mtParticles))	{    //. AlexMX comment this line// NO UNCOMMENT - DON'T WORK PROPERLY
            mt_dt = dt;
            fastdelegate::FastDelegate0<> delegate(this, &CParticlesObject::PerformAllTheWork_mt);
            Device.add_to_seq_parallel(delegate);
        }
        else
        {
            mt_dt = 0;
            IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
            VERIFY(V);
            if (!V)
                return;
            V->OnFrame(dt);
        }
    }
    UpdateSpatial();
}

void CParticlesObject::PerformAllTheWork(u32 _dt)
{
    if (GEnv.isDedicatedServer)
        return;

    // Update
    ScopeLock lock{ &render_lock };
    u32 dt = Device.dwTimeGlobal - dwLastTime;
    if (dt)
    {
        IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
        VERIFY(V);
        if (!V)
            return;
        // Claimed before the update, see renderable_Render.
        dwLastTime = Device.dwTimeGlobal;
        V->OnFrame(dt);
    }
    UpdateSpatial();
}

void CParticlesObject::PerformAllTheWork_mt()
{
    if (GEnv.isDedicatedServer)
        return;

    if (0 == mt_dt)
        return; //???
    ScopeLock lock{ &render_lock };
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    if (!V)
        return;
    V->OnFrame(mt_dt);
    mt_dt = 0;
}

void CParticlesObject::SetXFORM(const Fmatrix& m)
{
    if (GEnv.isDedicatedServer)
        return;

    ScopeLock lock{ &render_lock };
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    if (!V)
        return;
    m_source = m.c;
    m_source_known = true;
    V->UpdateParent(m, zero_vel, TRUE);
    renderable.xform.set(m);
    UpdateSpatial();
}

void CParticlesObject::UpdateParent(const Fmatrix& m, const Fvector& vel)
{
    if (GEnv.isDedicatedServer)
        return;

    ScopeLock lock{ &render_lock };
    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    VERIFY(V);
    if (!V)
        return;
    m_source = m.c;
    m_source_known = true;
    V->UpdateParent(m, vel, FALSE);
    UpdateSpatial();
}

// The sector an effect is drawn with is the one its source stands in. The middle of its bounds is not that place: a
// fire's smoke lifts it metres over the fire, through a roof and into the sector outside, and the whole effect - the
// flame with it - then went undrawn from wherever in the building that sector is out of sight.
Fvector CParticlesObject::spatial_sector_point()
{
    if (!m_source_known)
        return inherited::spatial_sector_point();
    // A little over the source, toward the middle of the bounds and never past it: a point on the floor would look
    // for its sector through the floor, and one lifted over a source under a ceiling would find the room above.
    const float up = clampr(inherited::spatial_sector_point().y - m_source.y, 0.f, 0.3f);
    return Fvector().set(m_source.x, m_source.y + up, m_source.z);
}

Fvector& CParticlesObject::Position() const
{
    if (GEnv.isDedicatedServer || !renderable.visual)
    {
        static Fvector _pos = Fvector().set(0, 0, 0);
        return _pos;
    }
    vis_data& vis = renderable.visual->getVisData();
    return vis.sphere.P;
}

float CParticlesObject::shedule_Scale() const
{
    if (GEnv.isDedicatedServer || !renderable.visual)
        return 5.0f;

    return Device.vCameraPosition.distance_to(Position()) / 200.f;
}

void CParticlesObject::renderable_Render(u32 context_id, IRenderable* root)
{
    if (!psDeviceFlags.test(rsDrawParticles))
        return;

    // The main pass, the rain pass, every sun cascade and every local light shadow map build
    // their graphs in parallel tasks, and each of them lands here for the same object. The
    // reference ran these passes one after another, so the first visit updated the effect and
    // the rest only added it. Unserialised, two tasks update the same effect at once: a group
    // OnFrame pushes and pops its child vectors while another task walks them in add_Visual,
    // and the same stopped child gets handed to model_Delete twice - the reported crashes in
    // CParticleManager::Update (garbage action list) and CModelPool::DeleteQueue (double free).
    // Every other way in (Play, Stop, the transform) takes the same lock: effects are created,
    // started and stopped from task workers too (see CPS_Instance) while the graphs are built.
    ScopeLock lock{ &render_lock };

    if (!renderable.visual)
        return;
    const auto dt = Device.dwTimeGlobal - dwLastTime;
    if (dt)
    {
        IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
        VERIFY(V);
        if (!V)
            return;
        // Claimed before the update: a render pass that reaches this object again in the same
        // frame only adds the visual.
        dwLastTime = Device.dwTimeGlobal;
        V->OnFrame(dt);
    }

    GEnv.Render->add_Visual(context_id, root, renderable.visual, renderable.xform);
}

bool CParticlesObject::IsAutoRemove()
{
    if (m_bAutoRemove)
        return true;
    else
        return false;
}
void CParticlesObject::SetAutoRemove(bool auto_remove)
{
    VERIFY(m_bStopping || !IsLooped());
    m_bAutoRemove = auto_remove;
}

//играются ли партиклы, отличается от PSI_Alive, тем что после
//остановки Stop партиклы могут еще доигрывать анимацию IsPlaying = true
bool CParticlesObject::IsPlaying()
{
    if (GEnv.isDedicatedServer)
        return false;

    IParticleCustom* V = smart_cast<IParticleCustom*>(renderable.visual);
    return V && !!V->IsPlaying();
}
