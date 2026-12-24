#include "stdafx.h"
#pragma hdrstop
#include "ParticleEffect.h"

#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/Environment.h"
#include "xrEngine/xr_collide_form.h"
#include "xrCore/Hitches.h"
#include "da_temporal.h"

extern float psHUD_FOV;

namespace xray::render
{
using namespace PS;

static void ApplyTexgen(CBackend& cmd_list, const Fmatrix& mVP)
{
    Fmatrix mTexgen;

    Fmatrix mTexelAdjust =
    {
        {0.5f, 0.0f, 0.0f}, 0.0f,
        {0.0f, -0.5f, 0.0f}, 0.0f,
        {0.0f, 0.0f, 1.0f}, 0.0f,
        {0.5f, 0.5f, 0.0f}, 1.0f
    };

    mTexgen.mul(mTexelAdjust, mVP);
    cmd_list.set_c("mVPTexgen", mTexgen);
}

//------------------------------------------------------------------------------
// The world the particles live in
//------------------------------------------------------------------------------
static void particle_wind(const Fvector& at, Fvector& velocity)
{
    const env::EnvironmentFrame& now = env::frame();
    const float exposure = now.WindExposure(at);
    if (exposure == 0.f)
        velocity.set(0.f, 0.f, 0.f);
    else
        velocity = now.wind.BreezeAt(at, 1.5f).mul(exposure);
}

static void particle_stir(const Fvector& at, Fvector& velocity) { velocity = env::frame().StirAt(at); }

static bool particle_stirred(const Fvector& at, float radius) { return env::frame().wind.sources.Reaches(at, radius); }

static bool particle_ray(
    const Fvector& from, const Fvector& way, float length, bool objects, float& range, Fvector& normal)
{
    if (!g_pWorld)
        return false;
    CObjectSpace& space = g_pWorld->ObjectSpace;
    collide::rq_result hit;
    if (!space.RayPick(from, way, length, objects ? collide::rqtBoth : collide::rqtStatic, hit, nullptr))
        return false;
    range = hit.range;
    if (hit.O)
        normal = shape_normal(*hit.O, u16(hit.element), Fvector().mad(from, way, hit.range), way);
    else
    {
        const CDB::TRI& face = space.GetStaticTris()[hit.element];
        const Fvector* verts = space.GetStaticVerts();
        normal.mknormal(verts[face.verts[0]], verts[face.verts[1]], verts[face.verts[2]]);
    }
    return true;
}

static constexpr particles::World particle_world{&particle_wind, &particle_stir, &particle_stirred, &particle_ray};

//------------------------------------------------------------------------------
// class CParticleEffect
//------------------------------------------------------------------------------
CParticleEffect::CParticleEffect()
{
    m_RT_Flags.zero();
    m_XFORM.identity();
}

CParticleEffect::~CParticleEffect() { OnDeviceDestroy(); }

void CParticleEffect::Play() { m_Effect.play(); }
void CParticleEffect::Stop(BOOL bDefferedStop) { m_Effect.stop(bDefferedStop); }

void CParticleEffect::UpdateParent(const Fmatrix& m, const Fvector& velocity, BOOL bXFORM)
{
    m_RT_Flags.set(flRT_XFORM, bXFORM);
    if (bXFORM)
        m_XFORM.set(m);
    else
    {
        m_InitialPosition = m.c;
        m_Effect.place(m, velocity);
    }
}

void CParticleEffect::OnFrame(u32 frame_dt)
{
    if (m_Def && m_Effect.playing())
    {
        m_Effect.advance(frame_dt, particle_world);
        if (!m_Effect.box().is_valid())
            return;
        vis.box.set(m_Effect.box());
        if (ParticlesCount())
            RImplementation.Quads.Add(*this);
    }
    else
    {
        vis.box.set(m_InitialPosition, m_InitialPosition);
        vis.box.grow(EPS_L);
    }
    vis.box.getsphere(vis.sphere.P, vis.sphere.R);
}

BOOL CParticleEffect::Compile(CPEDef* def)
{
    m_Def = def;
    OnDeviceCreate();
    if (m_Def)
    {
        const Hitches::Scope work(Hitches::Work::Particles, m_Def->m_Name.c_str());
        m_Effect.set(m_Def->m_Behaviour);
    }
    return TRUE;
}

u32 CParticleEffect::ParticlesCount() { return u32(m_Effect.particles().size()); }
//------------------------------------------------------------------------------
// Render
//------------------------------------------------------------------------------
void CParticleEffect::Copy(dxRender_Visual*) { FATAL("Can't duplicate particle system - NOT IMPLEMENTED"); }
void CParticleEffect::OnDeviceCreate()
{
    if (m_Def)
        shader = m_Def->m_CachedShader;
}

void CParticleEffect::OnDeviceDestroy() { shader.destroy(); }

float PS::distance_fade(const Fvector& pos, float reach)
{
    constexpr float fade_share = 0.15f;
    if (ps_r__particle_dist <= 0)
        return 1.f;
    const float limit = float(ps_r__particle_dist) * reach;
    return clampr((limit - Device.vCameraPosition.distance_to(pos)) / (limit * fade_share), 0.f, 1.f);
}

u32 CParticleEffect::PlaceQuads(u32 stage, u32 first)
{
    m_QuadStage = stage;
    m_QuadFirst = first;
    m_QuadCount = 0;
    if (!m_Def || !m_Def->m_Flags.is(CPEDef::dfSprite))
        return 0;
    Fvector pos = vis.sphere.P;
    if (m_RT_Flags.is(flRT_XFORM))
        m_XFORM.transform_tiny(pos);
    m_Fade = distance_fade(pos);
    if (m_Fade > 0.f)
        m_QuadCount = ParticlesCount();
    return m_QuadCount;
}

void CParticleEffect::WriteQuads(u32 index, ParticleQuadEffect& effect, std::span<ParticleQuadRecord> records) const
{
    if (!m_QuadCount)
        return;
    effect = m_Def->m_Quads;
    effect.fade = m_Fade;
    const Fmatrix& m = m_RT_Flags.is(flRT_XFORM) ? m_XFORM : Fidentity;
    effect.frame[0].set(m.i.x, m.j.x, m.k.x, m.c.x);
    effect.frame[1].set(m.i.y, m.j.y, m.k.y, m.c.y);
    effect.frame[2].set(m.i.z, m.j.z, m.k.z, m.c.z);

    const float share = m_Effect.between_steps();
    ParticleQuadRecord* record = &records[m_QuadFirst];
    for (const particles::Particle& particle : m_Effect.particles())
    {
        const particles::Look look = particles::between(particle.before, particle, share, m_Def->m_Frame.m_iFrameCount);
        const bool backward = particle.flags & particles::Particle::plays_backward;
        *record++ = {look.pos, look.rotation, look.size, look.color, index, look.vel, look.frame, backward};
    }
}

void CParticleEffect::Render(CBackend& cmd_list, float, bool)
{
    SGeometry* sprites = RImplementation.Quads.Geometry();
    if (!sprites || !m_QuadCount || m_QuadStage != RImplementation.Quads.Stage())
        return;

    const bool hudMode = GetHudMode();
    const Fmatrix oldProject = cmd_list.xforms.m_p;
    if (hudMode)
    {
        Fmatrix hudProject;
        hudProject.build_projection(
            deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, HUD_VIEWPORT_NEAR,
            env::frame().weather.far_plane);
        // Jittered like the rest of the scene the temporal pass resolves.
        hudProject = da_jitter_project(hudProject);

        Fmatrix hudFull;
        hudFull.mul(hudProject, cmd_list.xforms.m_v);
        cmd_list.set_xform_project(hudProject);
        RImplementation.rmNear(cmd_list);
        ApplyTexgen(cmd_list, hudFull);
    }

    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_Geometry(sprites);

    cmd_list.set_CullMode(m_Def->m_Flags.is(CPEDef::dfCulling) ?
            (m_Def->m_Flags.is(CPEDef::dfCullCCW) ? CULL_CCW : CULL_CW) :
            CULL_NONE);
    cmd_list.Render(gvk::PT_TRIANGLELIST, m_QuadFirst * 4, 0, m_QuadCount * 4, 0, m_QuadCount * 2);
    cmd_list.set_CullMode(CULL_CCW);
    if (hudMode)
    {
        RImplementation.rmNormal(cmd_list);
        cmd_list.set_xform_project(oldProject);
        ApplyTexgen(cmd_list, cmd_list.xforms.m_vp);
    }
}
} // namespace xray::render
