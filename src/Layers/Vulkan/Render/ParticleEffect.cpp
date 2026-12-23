#include "stdafx.h"
#pragma hdrstop
#include "ParticleEffect.h"

#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/Environment.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "da_temporal.h"

#include <xmmintrin.h>

extern float psHUD_FOV;

namespace xray::render
{
using namespace PS;

#pragma warning(disable : 4701) // " potentially uninitialized local variable" (magnitude_sse does initialize it)

static void ApplyTexgen(CBackend& cmd_list, const Fmatrix& mVP)
{
    Fmatrix mTexgen;

    Fmatrix mTexelAdjust =
    {
        0.5f, 0.0f, 0.0f, 0.0f,
        0.0f, -0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.5f, 0.5f, 0.0f, 1.0f
    };

    mTexgen.mul(mTexelAdjust, mVP);
    cmd_list.set_c("mVPTexgen", mTexgen);
}

//------------------------------------------------------------------------------
// The world the particles live in
//------------------------------------------------------------------------------
static void particle_wind(const Fvector& at, Fvector& velocity)
{
    velocity.set(0.f, 0.f, 0.f);
    if (!g_pGamePersistent || !g_pWorld)
        return;
    const auto& env = g_pGamePersistent->Environment();
    const float exposure = env.WindExposure(at);
    if (exposure != 0.f)
        velocity = env.WindAt(at, 1.5f).mul(exposure);
}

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
        normal.invert(way);
    else
    {
        const CDB::TRI& face = space.GetStaticTris()[hit.element];
        const Fvector* verts = space.GetStaticVerts();
        normal.mknormal(verts[face.verts[0]], verts[face.verts[1]], verts[face.verts[2]]);
    }
    return true;
}

static constexpr particles::World particle_world{&particle_wind, &particle_ray};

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

void CParticleEffect::RefreshShader()
{
    OnDeviceDestroy();
    OnDeviceCreate();
}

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
    if (m_Def)
    {
        // refresh shader
        RefreshShader();

        m_Effect.set(m_Def->m_Behaviour);
    }
    if (def)
        shader = def->m_CachedShader;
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
    {
        if (m_Def->m_Flags.is(CPEDef::dfSprite))
        {
            geom.create(FVF::F_LIT_FLIP, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
            if (m_Def)
                shader = m_Def->m_CachedShader;
        }
    }
}

void CParticleEffect::OnDeviceDestroy()
{
    if (m_Def)
    {
        if (m_Def->m_Flags.is(CPEDef::dfSprite))
        {
            geom.destroy();
            shader.destroy();
        }
    }
}

template <typename V>
IC void FillSprite_fpu(V*& pv, const Fvector& T, const Fvector& R, const Fvector& pos, const Fvector2& lt,
    const Fvector2& rb, float r1, float r2, u32 clr, float sina, float cosa)
{
    Fvector Vr, Vt;

    Vr.x = T.x * r1 * sina + R.x * r1 * cosa;
    Vr.y = T.y * r1 * sina + R.y * r1 * cosa;
    Vr.z = T.z * r1 * sina + R.z * r1 * cosa;

    Vt.x = T.x * r2 * cosa - R.x * r2 * sina;
    Vt.y = T.y * r2 * cosa - R.y * r2 * sina;
    Vt.z = T.z * r2 * cosa - R.z * r2 * sina;

    Fvector a, b, c, d;

    a.sub(Vt, Vr);
    b.add(Vt, Vr);

    c.invert(a);
    d.invert(b);

    pv->set(d.x + pos.x, d.y + pos.y, d.z + pos.z, clr, lt.x, rb.y);
    pv++;
    pv->set(a.x + pos.x, a.y + pos.y, a.z + pos.z, clr, lt.x, lt.y);
    pv++;
    pv->set(c.x + pos.x, c.y + pos.y, c.z + pos.z, clr, rb.x, rb.y);
    pv++;
    pv->set(b.x + pos.x, b.y + pos.y, b.z + pos.z, clr, rb.x, lt.y);
    pv++;
}

template <typename V>
IC void FillSprite_fpu(V*& pv, const Fvector& pos, const Fvector& dir, const Fvector2& lt, const Fvector2& rb,
    float r1, float r2, u32 clr, float sina, float cosa)
{
    const Fvector& T = dir;

    Fvector R;
    R.crossproduct(T, Device.vCameraDirection).normalize_safe();

    Fvector Vr, Vt;

    Vr.x = T.x * r1 * sina + R.x * r1 * cosa;
    Vr.y = T.y * r1 * sina + R.y * r1 * cosa;
    Vr.z = T.z * r1 * sina + R.z * r1 * cosa;

    Vt.x = T.x * r2 * cosa - R.x * r2 * sina;
    Vt.y = T.y * r2 * cosa - R.y * r2 * sina;
    Vt.z = T.z * r2 * cosa - R.z * r2 * sina;

    Fvector a, b, c, d;

    a.sub(Vt, Vr);
    b.add(Vt, Vr);

    c.invert(a);
    d.invert(b);

    pv->set(d.x + pos.x, d.y + pos.y, d.z + pos.z, clr, lt.x, rb.y);
    pv++;
    pv->set(a.x + pos.x, a.y + pos.y, a.z + pos.z, clr, lt.x, lt.y);
    pv++;
    pv->set(c.x + pos.x, c.y + pos.y, c.z + pos.z, clr, rb.x, rb.y);
    pv++;
    pv->set(b.x + pos.x, b.y + pos.y, b.z + pos.z, clr, rb.x, lt.y);
    pv++;
}

//----------------------------------------------------
template <typename V>
IC void FillSprite(V*& pv, const Fvector& T, const Fvector& R, const Fvector& pos, const Fvector2& lt,
    const Fvector2& rb, float r1, float r2, u32 clr, float sina, float cosa)
{
    __m128 Vr, Vt, T_, R_, _pos, _zz, _sa, _ca, a, b, c, d;

    _sa = _mm_set1_ps(sina);
    _ca = _mm_set1_ps(cosa);

    T_ = _mm_load_ss((float*)&T.x);
    T_ = _mm_loadh_pi(T_, (__m64*)&T.y);

    R_ = _mm_load_ss((float*)&R.x);
    R_ = _mm_loadh_pi(R_, (__m64*)&R.y);

    _pos = _mm_load_ss((float*)&pos.x);
    _pos = _mm_loadh_pi(_pos, (__m64*)&pos.y);

    _zz = _mm_setzero_ps();

    Vr = _mm_mul_ps(_mm_set1_ps(r1), _mm_add_ps(_mm_mul_ps(T_, _sa), _mm_mul_ps(R_, _ca)));
    Vt = _mm_mul_ps(_mm_set1_ps(r2), _mm_sub_ps(_mm_mul_ps(T_, _ca), _mm_mul_ps(R_, _sa)));

    a = _mm_sub_ps(Vt, Vr);
    b = _mm_add_ps(Vt, Vr);
    c = _mm_sub_ps(_zz, a);
    d = _mm_sub_ps(_zz, b);

    a = _mm_add_ps(a, _pos);
    d = _mm_add_ps(d, _pos);
    b = _mm_add_ps(b, _pos);
    c = _mm_add_ps(c, _pos);

    _mm_store_ss((float*)&pv->p.x, d);
    _mm_storeh_pi((__m64*)&pv->p.y, d);
    pv->color = clr;
    pv->t.set(lt.x, rb.y);
    pv++;

    _mm_store_ss((float*)&pv->p.x, a);
    _mm_storeh_pi((__m64*)&pv->p.y, a);
    pv->color = clr;
    pv->t.set(lt.x, lt.y);
    pv++;

    _mm_store_ss((float*)&pv->p.x, c);
    _mm_storeh_pi((__m64*)&pv->p.y, c);
    pv->color = clr;
    pv->t.set(rb.x, rb.y);
    pv++;

    _mm_store_ss((float*)&pv->p.x, b);
    _mm_storeh_pi((__m64*)&pv->p.y, b);
    pv->color = clr;
    pv->t.set(rb.x, lt.y);
    pv++;
}

template <typename V>
IC void FillSprite(V*& pv, const Fvector& pos, const Fvector& dir, const Fvector2& lt, const Fvector2& rb,
    float r1, float r2, u32 clr, float sina, float cosa)
{
    const Fvector& T = dir;
    Fvector R;

    __m128 _t, _t1, _t2, _r, _r1, _r2;

    // crossproduct

    _t = _mm_load_ss((float*)&T.x);
    _t = _mm_loadh_pi(_t, (__m64*)&T.y);

    _r = _mm_load_ss((float*)&Device.vCameraDirection.x);
    _r = _mm_loadh_pi(_r, (__m64*)&Device.vCameraDirection.y);

    _t1 = _mm_shuffle_ps(_t, _t, _MM_SHUFFLE(0, 3, 1, 2));
    _t2 = _mm_shuffle_ps(_t, _t, _MM_SHUFFLE(2, 0, 1, 3));

    _r1 = _mm_shuffle_ps(_r, _r, _MM_SHUFFLE(2, 0, 1, 3));
    _r2 = _mm_shuffle_ps(_r, _r, _MM_SHUFFLE(0, 3, 1, 2));

    _t1 = _mm_mul_ps(_t1, _r1);
    _t2 = _mm_mul_ps(_t2, _r2);

    _t1 = _mm_sub_ps(_t1, _t2); // z | y | 0 | x

    // normalize_safe

    _t2 = _mm_mul_ps(_t1, _t1); // zz | yy | 00 | xx
    _r1 = _mm_movehl_ps(_t2, _t2); // zz | yy | zz | yy
    _t2 = _mm_add_ss(_t2, _r1); // zz | yy | 00 | xx + yy
    _r1 = _mm_shuffle_ps(_r1, _r1, _MM_SHUFFLE(1, 1, 1, 1)); // zz | zz | zz | zz
    _t2 = _mm_add_ss(_t2, _r1); // zz | yy | 00 | xx + yy + zz

    _r1 = _mm_set_ss(std::numeric_limits<float>::min());

    if (_mm_comigt_ss(_t2, _r1))
    {
        _t2 = _mm_rsqrt_ss(_t2);
        _t2 = _mm_shuffle_ps(_t2, _t2, _MM_SHUFFLE(0, 0, 0, 0));
        _t1 = _mm_mul_ps(_t1, _t2);
    }

    _mm_store_ss((float*)&R.x, _t1);
    _mm_storeh_pi((__m64*)&R.y, _t1);

    FillSprite(pv, T, R, pos, lt, rb, r1, r2, clr, sina, cosa);
}

ICF void magnitude_sse(const Fvector& vec, float& res) // XXX: move this to Fvector class
{
    __m128 tv, tu;

    tv = _mm_load_ss((float*)&vec.x); // tv = 0 | 0 | 0 | x
    tv = _mm_loadh_pi(tv, (__m64*)&vec.y); // tv = z | y | 0 | x
    tv = _mm_mul_ps(tv, tv); // tv = zz | yy | 0 | xx
    tu = _mm_movehl_ps(tv, tv); // tu = zz | yy | zz | yy
    tv = _mm_add_ss(tv, tu); // tv = zz | yy | 0 | xx + yy
    tu = _mm_shuffle_ps(tu, tu, _MM_SHUFFLE(1, 1, 1, 1)); // tu = zz | zz | zz | zz
    tv = _mm_add_ss(tv, tu); // tv = zz | yy | 0 | xx + yy + zz
    tv = _mm_sqrt_ss(tv); // tv = zz | yy | 0 | sqrt( xx + yy + zz )
    _mm_store_ss((float*)&res, tv);
}

void CParticleEffect::ParticleRenderStream(FVF::LIT_FLIP* pv, std::span<const particles::Particle> particles)
{
    const u32 count = u32(particles.size());
    const auto renderParticles = [this, pv, particles](const TaskRange<u32>& range)
    {
        float sina = 0.0f;
        float cosa = 0.0f;
        float angle = float(0xFFFFFFFF);

        for (u32 i = range.begin(); i != range.end(); ++i)
        {
            const particles::Particle& m = particles[i];
            FVF::LIT_FLIP* particleVertices = pv + i * 4;
            FVF::LIT_FLIP* const quad = particleVertices;
            Fvector2 lt, rb;
            lt.set(0.f, 0.f);
            rb.set(1.f, 1.f);
            // The flipbook's next frame and the blend toward it (DOOM Eternal blends its frames): an animated
            // sequence plays smoothly at any speed instead of stepping frame to frame.
            Fvector2 next{};
            float blend = 0.f;

            if (angle != m.rotation)
            {
                angle = m.rotation;
                sina = sinf(angle);
                cosa = cosf(angle);
            }

            if (m_Def->m_Flags.is(CPEDef::dfFramed))
            {
                const int frame = iFloor(float(m.frame) / 255.f);
                m_Def->m_Frame.CalculateTC(frame, lt, rb);
                const int count = m_Def->m_Frame.m_iFrameCount;
                if (m_Def->m_Flags.is(CPEDef::dfAnimated) && count > 1)
                {
                    // Backward sequences blend toward the frame before, from the end of the current one.
                    const bool ccw = (m.flags & particles::Particle::plays_backward) != 0;
                    const float f = float(m.frame % 255u) / 255.f;
                    blend = ccw ? 1.f - f : f;
                    Fvector2 lt2, rb2;
                    m_Def->m_Frame.CalculateTC((frame + (ccw ? count - 1 : 1)) % count, lt2, rb2);
                    next.sub(lt2, lt);
                }
            }

            float r_x = m.size.x * 0.5f;
            float r_y = m.size.y * 0.5f;
            float speed = 0.f;
            bool speed_calculated = false;

            if (m_Def->m_Flags.is(CPEDef::dfVelocityScale))
            {
                magnitude_sse(m.vel, speed);
                speed_calculated = true;
                r_x += speed * m_Def->m_VelocityScale.x;
                r_y += speed * m_Def->m_VelocityScale.y;
            }

            if (m_Def->m_Flags.is(CPEDef::dfAlignToPath))
            {
                if (!speed_calculated)
                    magnitude_sse(m.vel, speed);

                if ((speed < EPS_S) && m_Def->m_Flags.is(CPEDef::dfWorldAlign))
                {
                    Fmatrix M;
                    M.setXYZ(m_Def->m_APDefaultRotation);
                    if (m_RT_Flags.is(CParticleEffect::flRT_XFORM))
                    {
                        Fvector p;
                        m_XFORM.transform_tiny(p, m.pos);
                        M.mulA_43(m_XFORM);
                        FillSprite(particleVertices, M.k, M.i, p, lt, rb, r_x, r_y, m.color, sina, cosa);
                    }
                    else
                    {
                        FillSprite(particleVertices, M.k, M.i, m.pos, lt, rb, r_x, r_y, m.color, sina, cosa);
                    }
                }
                else if ((speed >= EPS_S) && m_Def->m_Flags.is(CPEDef::dfFaceAlign))
                {
                    Fmatrix M;
                    M.identity();
                    M.k.div(m.vel, speed);
                    M.j.set(0, 1, 0);
                    if (_abs(M.j.dotproduct(M.k)) > .99f)
                        M.j.set(0, 0, 1);
                    M.i.crossproduct(M.j, M.k);
                    M.i.normalize();
                    M.j.crossproduct(M.k, M.i);
                    M.j.normalize();
                    if (m_RT_Flags.is(CParticleEffect::flRT_XFORM))
                    {
                        Fvector p;
                        m_XFORM.transform_tiny(p, m.pos);
                        M.mulA_43(m_XFORM);
                        FillSprite(particleVertices, M.j, M.i, p, lt, rb, r_x, r_y, m.color, sina, cosa);
                    }
                    else
                    {
                        FillSprite(particleVertices, M.j, M.i, m.pos, lt, rb, r_x, r_y, m.color, sina, cosa);
                    }
                }
                else
                {
                    Fvector dir;
                    if (speed >= EPS_S)
                        dir.div(m.vel, speed);
                    else
                        dir.setHP(-m_Def->m_APDefaultRotation.y, -m_Def->m_APDefaultRotation.x);
                    if (m_RT_Flags.is(CParticleEffect::flRT_XFORM))
                    {
                        Fvector p, d;
                        m_XFORM.transform_tiny(p, m.pos);
                        m_XFORM.transform_dir(d, dir);
                        FillSprite(particleVertices, p, d, lt, rb, r_x, r_y, m.color, sina, cosa);
                    }
                    else
                    {
                        FillSprite(particleVertices, m.pos, dir, lt, rb, r_x, r_y, m.color, sina, cosa);
                    }
                }
            }
            else
            {
                if (m_RT_Flags.is(CParticleEffect::flRT_XFORM))
                {
                    Fvector p;
                    m_XFORM.transform_tiny(p, m.pos);
                    FillSprite(
                        particleVertices, Device.vCameraTop, Device.vCameraRight, p, lt, rb, r_x, r_y, m.color, sina, cosa);
                }
                else
                {
                    FillSprite(particleVertices, Device.vCameraTop, Device.vCameraRight, m.pos, lt, rb, r_x, r_y,
                        m.color, sina, cosa);
                }
            }
            // The corners in FillSprite's order, from lt/rb: the mapped buffer is write-combined and never read back.
            quad[0].t2.set(lt.x + next.x, rb.y + next.y, blend);
            quad[1].t2.set(lt.x + next.x, lt.y + next.y, blend);
            quad[2].t2.set(rb.x + next.x, rb.y + next.y, blend);
            quad[3].t2.set(rb.x + next.x, lt.y + next.y, blend);
        }
    };

    constexpr u32 minimumParallelParticles = 512;
    const size_t workerCount = TaskScheduler ? TaskScheduler->GetWorkersCount() : 1;
    const u32 parallelThreshold =
        std::max(minimumParallelParticles, static_cast<u32>(std::min<size_t>(workerCount * 32, u32(-1))));
    if (workerCount > 1 && count >= parallelThreshold)
        xr_parallel_for(TaskRange<u32>(0, count, 64), renderParticles);
    else
        renderParticles(TaskRange<u32>(0, count));
}

void CParticleEffect::Render(CBackend& cmd_list, float, bool use_fast_geo)
{

    // Distance threshold (r__particle_dist), before everything else: a culled effect must
    // cost neither the particle fetch, nor the buffer lock, nor the draw. Sibling measured
    // 0.72 -> 0.53 ms at 200 m on Jupiter; the cut is hard - if far smoke visibly pops,
    // the fix is a fade near the edge, not a higher threshold.
    if (ps_r__particle_dist > 0)
    {
        Fvector effect_pos;
        if (m_RT_Flags.is(flRT_XFORM))
            m_XFORM.transform_tiny(effect_pos, vis.sphere.P);
        else
            effect_pos = vis.sphere.P;

        const float lim = float(ps_r__particle_dist);
        if (Device.vCameraPosition.distance_to_sqr(effect_pos) > lim * lim)
            return;
    }

    u32 dwOffset, dwCount;
    const u32 p_cnt = ParticlesCount();

    if (p_cnt > 0)
    {
        if (m_Def && m_Def->m_Flags.is(CPEDef::dfSprite))
        {
            FVF::LIT_FLIP* pv_start = (FVF::LIT_FLIP*)RImplementation.Vertex.Lock(p_cnt * 4, geom->vb_stride, dwOffset);

            ParticleRenderStream(pv_start, m_Effect.particles());

            dwCount = p_cnt << 2;

            RImplementation.Vertex.Unlock(dwCount, geom->vb_stride);
            if (dwCount)
            {
                const bool hudMode = GetHudMode();
                const Fmatrix oldProject = cmd_list.xforms.m_p;
                if (hudMode)
                {
                    Fmatrix hudProject;
                    hudProject.build_projection(
                        deg2rad(psHUD_FOV * Device.fFOV), Device.fASPECT, HUD_VIEWPORT_NEAR,
                        g_pGamePersistent->Environment().CurrentEnv.far_plane);
                    // Jittered like the rest of the scene the temporal pass resolves.
                    hudProject = da_jitter_project(hudProject);

                    Fmatrix hudFull;
                    hudFull.mul(hudProject, cmd_list.xforms.m_v);
                    cmd_list.set_xform_project(hudProject);
                    RImplementation.rmNear(cmd_list);
                    ApplyTexgen(cmd_list, hudFull);
                }

                cmd_list.set_xform_world(Fidentity);
                cmd_list.set_Geometry(geom);

                cmd_list.set_CullMode(m_Def->m_Flags.is(CPEDef::dfCulling) ?
                        (m_Def->m_Flags.is(CPEDef::dfCullCCW) ? CULL_CCW : CULL_CW) :
                        CULL_NONE);
                cmd_list.Render(gvk::PT_TRIANGLELIST, dwOffset, 0, dwCount, 0, dwCount / 2);
                cmd_list.set_CullMode(CULL_CCW);
                if (hudMode)
                {
                    RImplementation.rmNormal(cmd_list);
                    cmd_list.set_xform_project(oldProject);
                    ApplyTexgen(cmd_list, cmd_list.xforms.m_vp);
                }
            }
        }
    }
}

} // namespace xray::render
