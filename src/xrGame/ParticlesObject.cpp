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
    m_frame.identity();
    float time_limit = 0.0f;

    // create visual
    renderable.visual = GEnv.Render->model_CreateParticles(p_name);
    // a name missing from particles.xr yields a null visual (mod data)
    m_effect = renderable.visual ? renderable.visual->dcast_ParticleCustom() : nullptr;
    if (!m_effect)
    {
        Msg("! Particle system '%s' was not created - not in particles.xr; the object stays without an effect",
            p_name ? p_name : "(unnamed)");
        time_limit = 1.0f;
    }
    else
        time_limit = m_effect->GetTimeLimit();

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
}

void CParticlesObject::UpdateSpatial()
{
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

const shared_str CParticlesObject::Name() { return m_effect ? m_effect->Name() : ""; }

//----------------------------------------------------
void CParticlesObject::Move(const Fmatrix& m, const Fvector& vel, bool local)
{
    m_frame = m;
    m_velocity = vel;
    m_placed = true;
    m_orders.move = true;
    m_orders.local = local;
}

void CParticlesObject::SetXFORM(const Fmatrix& m) { Move(m, zero_vel, true); }
void CParticlesObject::UpdateParent(const Fmatrix& m, const Fvector& vel) { Move(m, vel, false); }

void CParticlesObject::Play(bool bHudMode)
{
    VERIFY(m_effect);
    m_orders.hud |= bHudMode;
    m_orders.play = true;
    m_orders.stop = false;
    m_bStopping = false;
}

void CParticlesObject::play_at_pos(const Fvector& pos, BOOL xform)
{
    Fmatrix m;
    m.translate(pos);
    Move(m, zero_vel, xform);
    Play(false);
}

void CParticlesObject::Stop(BOOL bDefferedStop)
{
    VERIFY(m_effect);
    if (bDefferedStop)
        m_orders.stop = true;
    else
    {
        m_orders.clear = true;
        m_orders.play = m_orders.stop = false;
    }
    m_bStopping = true;
}

void CParticlesObject::Simulate(u32 dt)
{
    if (m_bDead || !m_effect)
        return;

    const auto orders = std::exchange(m_orders, {});
    if (orders.move)
    {
        m_effect->UpdateParent(m_frame, m_velocity, orders.local);
        if (orders.local)
            renderable.xform = m_frame;
    }
    if (orders.hud)
        m_effect->SetHudMode(TRUE);
    if (orders.clear)
        m_effect->Stop(FALSE);

    if (orders.play)
    {
        // Its time begins now, with its first step.
        m_effect->Play();
        dt = 0;
    }
    else if (orders.stop)
        m_effect->Stop(TRUE);
    m_effect->OnFrame(dt);
    if (orders.play && orders.stop)
        m_effect->Stop(TRUE);
}

void CParticlesObject::Settle(u32 dt)
{
    if (m_bDead)
        return;
    inherited::Settle(dt);
    if (!m_bDead)
        UpdateSpatial();
}

// The sector an effect is drawn with is the one its source stands in. The middle of its bounds is not that place: a
// fire's smoke lifts it metres over the fire, through a roof and into the sector outside, and the whole effect - the
// flame with it - then went undrawn from wherever in the building that sector is out of sight.
Fvector CParticlesObject::spatial_sector_point()
{
    if (!m_placed)
        return inherited::spatial_sector_point();
    const Fvector& source = m_frame.c;
    // A little over the source, toward the middle of the bounds and never past it: a point on the floor would look
    // for its sector through the floor, and one lifted over a source under a ceiling would find the room above.
    const float up = clampr(inherited::spatial_sector_point().y - source.y, 0.f, 0.3f);
    return Fvector().set(source.x, source.y + up, source.z);
}

Fvector& CParticlesObject::Position() const
{
    if (!renderable.visual)
    {
        static Fvector _pos = Fvector().set(0, 0, 0);
        return _pos;
    }
    vis_data& vis = renderable.visual->getVisData();
    return vis.sphere.P;
}

void CParticlesObject::renderable_Render(u32 context_id, IRenderable* root)
{
    if (psDeviceFlags.test(rsDrawParticles) && renderable.visual)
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
    return m_effect && (m_orders.play || (!m_orders.clear && m_effect->IsPlaying()));
}
