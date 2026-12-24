#include "stdafx.h"

#include "ParticleGroup.h"
#include "PSLibrary.h"
#include "ParticleEffect.h"
#include "xrEngine/da_particle_suppress.h"

namespace xray::render
{
using namespace PS;

//------------------------------------------------------------------------------
CPGDef::CPGDef()
{
    m_Flags.zero();
    m_fTimeLimit = 0.f;
}

CPGDef::~CPGDef()
{
    for (auto& e : m_Effects)
        xr_delete(e);
    m_Effects.clear();
}

void CPGDef::SetName(LPCSTR name) { m_Name = name; }

//------------------------------------------------------------------------------
// I/O part
//------------------------------------------------------------------------------
BOOL CPGDef::Load(IReader& F)
{
    R_ASSERT(F.find_chunk(PGD_CHUNK_VERSION));
    u16 version = F.r_u16();

    if (version != PGD_VERSION)
    {
        Log("!Unsupported PG version. Load failed.");
        return FALSE;
    }

    R_ASSERT(F.find_chunk(PGD_CHUNK_NAME));
    F.r_stringZ(m_Name);

    F.r_chunk_safe(PGD_CHUNK_FLAGS, &m_Flags, sizeof(m_Flags));

    if (F.find_chunk(PGD_CHUNK_TIME_LIMIT))
        m_fTimeLimit = F.r_float();
    else
        m_fTimeLimit = 0.0f;

    bool dont_calc_timelimit = m_fTimeLimit > 0.0f;
    if (F.find_chunk(PGD_CHUNK_EFFECTS))
    {
        m_Effects.resize(F.fits(F.r_u32(), 4 * sizeof(char) + 3 * sizeof(u32)));
        for (auto& e : m_Effects)
        {
            e = xr_new<SEffect>();
            F.r_stringZ(e->m_EffectName);
            F.r_stringZ(e->m_OnPlayChildName);
            F.r_stringZ(e->m_OnBirthChildName);
            F.r_stringZ(e->m_OnDeadChildName);
            e->m_Time0 = F.r_float();
            e->m_Time1 = F.r_float();
            e->m_Flags.assign(F.r_u32());

            if (!dont_calc_timelimit)
                m_fTimeLimit = _max(m_fTimeLimit, e->m_Time1);
        }
    }
    return TRUE;
}

BOOL CPGDef::Load2(CInifile& ini)
{
    m_Flags.assign(ini.r_u32("_group", "flags"));

    m_Effects.resize(ini.r_u32("_group", "effects_count"));

    u32 counter = 0;
    string256 buff;
    for (auto it = m_Effects.begin(); it != m_Effects.end(); ++it, ++counter)
    {
        *it = xr_new<SEffect>();

        xr_sprintf(buff, sizeof(buff), "effect_%04d", counter);

        (*it)->m_EffectName = ini.r_string(buff, "effect_name");
        (*it)->m_OnPlayChildName = ini.r_string(buff, "on_play_child");
        (*it)->m_OnBirthChildName = ini.r_string(buff, "on_birth_child");
        (*it)->m_OnDeadChildName = ini.r_string(buff, "on_death_child");

        (*it)->m_Time0 = ini.r_float(buff, "time0");
        (*it)->m_Time1 = ini.r_float(buff, "time1");
        (*it)->m_Flags.assign(ini.r_u32(buff, "flags"));
    }
    m_fTimeLimit = ini.r_float("_group", "timelimit");
    return TRUE;
}

//------------------------------------------------------------------------------
// Particle Group item
//------------------------------------------------------------------------------
void CParticleGroup::SItem::Set(const CPGDef::SEffect& def, CParticleEffect* e)
{
    _def = &def;
    _effect = e;
    e->SetListener(this);
}
void CParticleGroup::SItem::Clear()
{
    VisualVec visuals;
    GetVisuals(visuals);
    for (auto& visual : visuals)
        RImplementation.model_Delete((IRenderVisual*&)visual, false);

    //	Igor: zero all pointers! Previous code didn't zero _source_ pointers,
    //	just temporary ones.
    _effect = nullptr;
    _children_related.clear();
    _children_free.clear();
}

// An effect a particle plays is where the particle is, turned as its emitter, and moves as the particle does.
static void FollowParticle(const CParticleEffect& emitter, const particles::Particle& particle, CParticleEffect& child)
{
    Fvector velocity;
    velocity.sub(particle.pos, particle.posB).div(particles::Effect::step_seconds);
    Fmatrix M;
    if (emitter.m_RT_Flags.is(CParticleEffect::flRT_XFORM))
    {
        M.set(emitter.m_XFORM);
        M.transform_dir(velocity);
        emitter.m_XFORM.transform_tiny(M.c, particle.pos);
    }
    else
        M.translate(particle.pos);
    child.UpdateParent(M, velocity, FALSE);
}

void CParticleGroup::SItem::StartChild(CPEDef* child, const particles::Particle& particle, VisualVec& children)
{
    if (!child || da_particle_suppressed(child->Name()))
        return;
    CParticleEffect* emitter = static_cast<CParticleEffect*>(_effect);
    CParticleEffect* C = static_cast<CParticleEffect*>(RImplementation.Models->CreatePE(child));
    C->SetHudMode(emitter->GetHudMode());
    C->Play();
    FollowParticle(*emitter, particle, *C);
    children.push_back(C);
}

void CParticleGroup::SItem::on_birth(const particles::Particle& particle)
{
    StartChild(_def->m_OnBirthChild, particle, _children_free);
    StartChild(_def->m_OnPlayChild, particle, _children_related);
}

void CParticleGroup::SItem::on_death(const particles::Particle& particle, u32 index)
{
    // A suppressed on-play child is never started, so its list stays empty.
    if (index < _children_related.size())
    {
        dxRender_Visual* child = _children_related[index];
        static_cast<CParticleEffect*>(child)->Stop(TRUE);
        _children_free.push_back(child);
        _children_related[index] = _children_related.back();
        _children_related.pop_back();
    }
    StartChild(_def->m_OnDeadChild, particle, _children_free);
}

void CParticleGroup::SItem::Play()
{
    CParticleEffect* E = static_cast<CParticleEffect*>(_effect);
    if (E)
        E->Play();
}
void CParticleGroup::SItem::Stop(BOOL def_stop)
{
    // stop all effects
    CParticleEffect* E = static_cast<CParticleEffect*>(_effect);
    if (E)
        E->Stop(def_stop);

    for (auto& p : _children_related)
        static_cast<CParticleEffect*>(p)->Stop(def_stop);
    for (auto& p : _children_free)
        static_cast<CParticleEffect*>(p)->Stop(def_stop);

    // and delete if !deffered
    if (!def_stop)
    {
        for (auto& child : _children_related)
            RImplementation.Models->DeleteLater(child);

        for (auto& child : _children_free)
            RImplementation.Models->DeleteLater(child);

        _children_related.clear();
        _children_free.clear();
    }
}
bool CParticleGroup::SItem::IsPlaying() const
{
    CParticleEffect* E = static_cast<CParticleEffect*>(_effect);
    return E ? E->IsPlaying() : false;
}

void CParticleGroup::SItem::UpdateParent(const Fmatrix& m, const Fvector& velocity, BOOL bXFORM)
{
    CParticleEffect* E = static_cast<CParticleEffect*>(_effect);
    if (E)
        E->UpdateParent(m, velocity, bXFORM);
}

//------------------------------------------------------------------------------

void CParticleGroup::SItem::OnFrame(u32 u_dt, Fbox& box, bool& bPlaying)
{
    CParticleEffect* E1 = static_cast<CParticleEffect*>(_effect);
    if (E1)
    {
        E1->OnFrame(u_dt);
        if (E1->IsPlaying())
        {
            bPlaying = true;
            if (E1->vis.box.is_valid())
                box.merge(E1->vis.box);
            const auto particles = E1->Particles();
            VERIFY(particles.size() == _children_related.size() || _children_related.empty());
            const size_t count = std::min(particles.size(), _children_related.size());
            for (size_t i = 0; i < count; ++i)
                FollowParticle(*E1, particles[i], *static_cast<CParticleEffect*>(_children_related[i]));
        }
    }

    if (!_children_related.empty())
    {
        for (auto& p : _children_related)
        {
            CParticleEffect* E = static_cast<CParticleEffect*>(p);
            if (E)
            {
                E->OnFrame(u_dt);
                if (E->IsPlaying())
                {
                    bPlaying = true;
                    if (E->vis.box.is_valid())
                        box.merge(E->vis.box);
                }
                else
                {
                    if (_def->m_Flags.is(CPGDef::SEffect::flOnPlayChildRewind))
                    {
                        E->Play();
                    }
                }
            }
        }
    }
    if (!_children_free.empty())
    {
        u32 rem_cnt = 0;
        for (auto& child : _children_free)
        {
            CParticleEffect* E = static_cast<CParticleEffect*>(child);
            if (!E)
                continue;

            E->OnFrame(u_dt);
            if (E->IsPlaying())
            {
                bPlaying = true;
                if (E->vis.box.is_valid())
                    box.merge(E->vis.box);
            }
            else
            {
                rem_cnt++;
                RImplementation.Models->DeleteLater(child);
            }
        }
        // remove if stopped
        if (rem_cnt)
        {
            const auto new_end = std::remove_if(_children_free.begin(), _children_free.end(), [](const dxRender_Visual* x)
            {
                return x == nullptr;
            });
            _children_free.erase(new_end, _children_free.end());
        }
    }
}
void CParticleGroup::SItem::OnDeviceCreate()
{
    VisualVec visuals;
    GetVisuals(visuals);
    for (auto& visual : visuals)
        static_cast<CParticleEffect*>(visual)->OnDeviceCreate();
}
void CParticleGroup::SItem::OnDeviceDestroy()
{
    VisualVec visuals;
    GetVisuals(visuals);
    for (auto& visual : visuals)
        static_cast<CParticleEffect*>(visual)->OnDeviceDestroy();
}
u32 CParticleGroup::SItem::ParticlesCount()
{
    u32 p_count = 0;
    VisualVec visuals;
    GetVisuals(visuals);
    for (auto& visual : visuals)
        p_count += static_cast<CParticleEffect*>(visual)->ParticlesCount();
    return p_count;
}

//------------------------------------------------------------------------------
// Particle Group part
//------------------------------------------------------------------------------
CParticleGroup::CParticleGroup()
{
    m_RT_Flags.zero();
}

CParticleGroup::~CParticleGroup()
{
    for (auto& pg : items)
        pg.Clear();
    items.clear();
}

void CParticleGroup::OnFrame(u32 u_dt)
{
    if (m_Def && m_RT_Flags.is(flRT_Playing))
    {
        float ct = m_CurrentTime;
        float f_dt = float(u_dt) / 1000.f;
        for (CPGDef::EffectVec::const_iterator e_it = m_Def->m_Effects.begin(); e_it != m_Def->m_Effects.end(); ++e_it)
        {
            if ((*e_it)->m_Flags.is(CPGDef::SEffect::flEnabled))
            {
                VERIFY(items.size() == m_Def->m_Effects.size());
                SItem& I = items[e_it - m_Def->m_Effects.begin()];
                if (I.IsPlaying())
                {
                    if ((ct <= (*e_it)->m_Time1) && (ct + f_dt >= (*e_it)->m_Time1))
                        I.Stop((*e_it)->m_Flags.is(CPGDef::SEffect::flDefferedStop));
                }
                else
                {
                    if (!m_RT_Flags.is(flRT_DefferedStop))
                        if ((ct <= (*e_it)->m_Time0) && (ct + f_dt >= (*e_it)->m_Time0))
                            I.Play();
                }
            }
        }
        m_CurrentTime += f_dt;
        if ((m_CurrentTime > m_Def->m_fTimeLimit) && (m_Def->m_fTimeLimit > 0.f))
            if (!m_RT_Flags.is(flRT_DefferedStop))
                Stop(true);

        bool bPlaying = false;
        Fbox box;
        box.invalidate();
        for (auto& item : items)
            item.OnFrame(u_dt, box, bPlaying);

        if (m_RT_Flags.is(flRT_DefferedStop) && !bPlaying)
        {
            m_RT_Flags.set(flRT_Playing | flRT_DefferedStop, FALSE);
        }
        if (box.is_valid())
        {
            vis.box.set(box);
            vis.box.getsphere(vis.sphere.P, vis.sphere.R);
        }
    }
    else
    {
        vis.box.set(m_InitialPosition, m_InitialPosition);
        vis.box.grow(EPS_L);
        vis.box.getsphere(vis.sphere.P, vis.sphere.R);
    }
}

void CParticleGroup::UpdateParent(const Fmatrix& m, const Fvector& velocity, BOOL bXFORM)
{
    m_InitialPosition = m.c;
    for (auto& item : items)
        item.UpdateParent(m, velocity, bXFORM);
}

BOOL CParticleGroup::Compile(CPGDef* def)
{
    m_Def = def;

    // destroy existing
    for (auto& item : items)
        item.Clear();
    items.clear();

    // create new
    if (m_Def)
    {
        items.resize(m_Def->m_Effects.size());
        for (size_t i = 0; i < items.size(); ++i)
        {
            // An effect that is not played stays an empty item: every reader of _effect tolerates the null.
            const CPGDef::SEffect& effect = *m_Def->m_Effects[i];
            if (effect.m_Effect && !da_particle_suppressed(effect.m_Effect->Name()))
                items[i].Set(effect, static_cast<CParticleEffect*>(RImplementation.Models->CreatePE(effect.m_Effect)));
        }
    }
    return TRUE;
}

void CParticleGroup::Play()
{
    m_CurrentTime = 0;
    m_RT_Flags.set(flRT_DefferedStop, FALSE);
    m_RT_Flags.set(flRT_Playing, TRUE);
}

void CParticleGroup::Stop(BOOL bDefferedStop)
{
    if (bDefferedStop)
    {
        m_RT_Flags.set(flRT_DefferedStop, TRUE);
    }
    else
    {
        m_RT_Flags.set(flRT_Playing, FALSE);
    }
    for (auto& item : items)
        item.Stop(bDefferedStop);
}

void CParticleGroup::OnDeviceCreate()
{
    for (auto& item : items)
        item.OnDeviceCreate();
}

void CParticleGroup::OnDeviceDestroy()
{
    for (auto& item : items)
        item.OnDeviceDestroy();
}

u32 CParticleGroup::ParticlesCount()
{
    int p_count = 0;
    for (auto& item : items)
        p_count += item.ParticlesCount();
    return p_count;
}

void CParticleGroup::SetHudMode(BOOL b)
{
    // A suppressed item has no effect (Compile).
    for (auto& item : items)
        if (auto* E = static_cast<CParticleEffect*>(item._effect))
            E->SetHudMode(b);
}

BOOL CParticleGroup::GetHudMode()
{
    for (const auto& item : items)
        if (auto* E = static_cast<CParticleEffect*>(item._effect))
            return E->GetHudMode();
    return false;
}
} // namespace xray::render
