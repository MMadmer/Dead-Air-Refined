#include "stdafx.h"
#pragma hdrstop

#include "Motion.hpp"
#include "AnimationBlendSettings.hpp"
#include "xrCore/Animation/Envelope.hpp"

#define EOBJ_OMOTION 0x1100
#define EOBJ_SMOTION 0x1200
#define EOBJ_OMOTION_VERSION 0x0005
#define EOBJ_SMOTION_VERSION 0x0007

//------------------------------------------------------------------------------------------
// CCustomMotion
//------------------------------------------------------------------------------------------
CCustomMotion::CCustomMotion() : mtype(), iFrameStart(), iFrameEnd(), fFPS(30.) {}

CCustomMotion::CCustomMotion(CCustomMotion* source) { *this = *source; }
CCustomMotion::~CCustomMotion() {}
void CCustomMotion::Save(IWriter& F)
{
    F.w_stringZ(name);
    F.w_u32(iFrameStart);
    F.w_u32(iFrameEnd);
    F.w_float(fFPS);
}

bool CCustomMotion::Load(IReader& F)
{
    F.r_stringZ(name);
    iFrameStart = F.r_u32();
    iFrameEnd = F.r_u32();
    fFPS = F.r_float();
    return true;
}

//------------------------------------------------------------------------------------------
// Object Motion
//------------------------------------------------------------------------------------------
COMotion::COMotion() : CCustomMotion()
{
    mtype = mtObject;
    for (size_t ch = 0; ch < ctMaxChannel; ch++)
        envs[ch] = xr_new<CEnvelope>();
}

COMotion::COMotion(COMotion* source) : CCustomMotion(source)
{
    // bone motions
    mtype = source->mtype;
    for (size_t ch = 0; ch < ctMaxChannel; ch++)
        envs[ch] = xr_new<CEnvelope>(source->envs[ch]);
}

COMotion::~COMotion() { Clear(); }
void COMotion::Clear()
{
    for (size_t ch = 0; ch < ctMaxChannel; ch++)
        xr_delete(envs[ch]);
}

void COMotion::_Evaluate(float t, Fvector& T, Fvector& R) const
{
    T.x = envs[ctPositionX]->Evaluate(t);
    T.y = envs[ctPositionY]->Evaluate(t);
    T.z = envs[ctPositionZ]->Evaluate(t);

    R.y = envs[ctRotationH]->Evaluate(t);
    R.x = envs[ctRotationP]->Evaluate(t);
    R.z = envs[ctRotationB]->Evaluate(t);
}

void COMotion::SaveMotion(const char* buf)
{
    CMemoryWriter F;
    F.open_chunk(EOBJ_OMOTION);
    Save(F);
    F.close_chunk();
    if (!F.save_to(buf))
        Log("!Can't save object motion:", buf);
}

bool COMotion::LoadMotion(const char* buf)
{
    destructor<IReader> F(FS.r_open(buf));
    R_ASSERT(F().find_chunk(EOBJ_OMOTION));
    return Load(F());
}

void COMotion::Save(IWriter& F)
{
    CCustomMotion::Save(F);
    F.w_u16(EOBJ_OMOTION_VERSION);
    for (size_t ch = 0; ch < ctMaxChannel; ch++)
        envs[ch]->Save(F);
}

bool COMotion::Load(IReader& F)
{
    CCustomMotion::Load(F);
    u16 vers = F.r_u16();
    if (vers == 0x0003)
    {
        Clear();
        for (size_t ch = 0; ch < ctMaxChannel; ch++)
        {
            envs[ch] = xr_new<CEnvelope>();
            envs[ch]->Load_1(F);
        }
    }
    else if (vers == 0x0004)
    {
        Clear();
        envs[ctPositionX] = xr_new<CEnvelope>();
        envs[ctPositionX]->Load_2(F);
        envs[ctPositionY] = xr_new<CEnvelope>();
        envs[ctPositionY]->Load_2(F);
        envs[ctPositionZ] = xr_new<CEnvelope>();
        envs[ctPositionZ]->Load_2(F);
        envs[ctRotationP] = xr_new<CEnvelope>();
        envs[ctRotationP]->Load_2(F);
        envs[ctRotationH] = xr_new<CEnvelope>();
        envs[ctRotationH]->Load_2(F);
        envs[ctRotationB] = xr_new<CEnvelope>();
        envs[ctRotationB]->Load_2(F);
    }
    else
    {
        if (vers != EOBJ_OMOTION_VERSION)
            return false;
        Clear();
        for (size_t ch = 0; ch < ctMaxChannel; ch++)
        {
            envs[ch] = xr_new<CEnvelope>();
            envs[ch]->Load_2(F);
        }
    }
    return true;
}

float COMotion::GetLength(float* mn, float* mx) const
{
    float ln, len = 0.f;
    for (size_t ch = 0; ch < ctMaxChannel; ch++)
        if ((ln = envs[ch]->GetLength(mn, mx)) > len)
            len = ln;
    return len;
}
CSMotion::CSMotion() : CCustomMotion()
{
    mtype = mtSkeleton;
    m_BoneOrPart = BI_NONE;
    fSpeed = 1.0f;
    fAccrue = AnimationBlend::RateFromTime(AnimationBlend::g_times->default_motion_accrue_time);
    fFalloff = AnimationBlend::RateFromTime(AnimationBlend::g_times->default_motion_falloff_time);
    fPower = 1.f;
    m_Flags.zero();
}

CSMotion::CSMotion(CSMotion* source) : CCustomMotion(source)
{
    // bone motions
    st_BoneMotion* src;
    st_BoneMotion* dest;
    for (u32 i = 0; i < bone_mots.size(); i++)
    {
        dest = &bone_mots[i];
        src = &source->bone_mots[i];
        for (size_t ch = 0; ch < ctMaxChannel; ch++)
            dest->envs[ch] = xr_new<CEnvelope>(src->envs[ch]);
    }
}

CSMotion::~CSMotion() { Clear(); }
void CSMotion::Clear()
{
    for (auto bm_it = bone_mots.begin(); bm_it != bone_mots.end(); ++bm_it)
    {
        for (size_t ch = 0; ch < ctMaxChannel; ch++)
            xr_delete(bm_it->envs[ch]);
    }
    bone_mots.clear();
}

void CSMotion::SaveMotion(const char* buf)
{
    CMemoryWriter F;
    F.open_chunk(EOBJ_SMOTION);
    Save(F);
    F.close_chunk();
    if (!F.save_to(buf))
        Log("!Can't save skeleton motion:", buf);
}

bool CSMotion::LoadMotion(const char* buf)
{
    destructor<IReader> F(FS.r_open(buf));
    R_ASSERT(F().find_chunk(EOBJ_SMOTION));
    return Load(F());
}

void CSMotion::Save(IWriter& F)
{
    CCustomMotion::Save(F);
    F.w_u16(EOBJ_SMOTION_VERSION);
    F.w_s8(m_Flags.get());
    F.w_u16(m_BoneOrPart);
    F.w_float(fSpeed);
    F.w_float(fAccrue);
    F.w_float(fFalloff);
    F.w_float(fPower);
    F.w_u16((u16)bone_mots.size());
    for (auto bm_it = bone_mots.begin(); bm_it != bone_mots.end(); ++bm_it)
    {
        xr_strlwr(bm_it->name);
        F.w_stringZ(bm_it->name);
        F.w_u8(bm_it->m_Flags.get());
        for (size_t ch = 0; ch < ctMaxChannel; ch++)
            bm_it->envs[ch]->Save(F);
    }
    const u32 sz = u32(marks.size());
    F.w_u32(sz);
    for (size_t i = 0; i < sz; ++i)
        marks[i].Save(&F);
}

bool CSMotion::Load(IReader& F)
{
    CCustomMotion::Load(F);
    u16 vers = F.r_u16();
    if (vers == 0x0004)
    {
        m_BoneOrPart = u16(F.r_u32() & 0xffff);
        m_Flags.set(esmFX, F.r_u8());
        m_Flags.set(esmStopAtEnd, F.r_u8());
        fSpeed = F.r_float();
        fAccrue = F.r_float();
        fFalloff = F.r_float();
        fPower = F.r_float();
        bone_mots.resize(F.fits(F.r_u32(), sizeof(u32)));
        string64 temp_buf;
        for (auto bm_it = bone_mots.begin(); bm_it != bone_mots.end(); ++bm_it)
        {
            bm_it->SetName(xr_itoa(int(bm_it - bone_mots.begin()), temp_buf, 10));
            bm_it->m_Flags.assign((u8)F.r_u32());
            for (size_t ch = 0; ch < ctMaxChannel; ch++)
            {
                bm_it->envs[ch] = xr_new<CEnvelope>();
                bm_it->envs[ch]->Load_1(F);
            }
        }
    }
    else
    {
        if (vers == 0x0005)
        {
            m_Flags.assign((u8)F.r_u32());
            m_BoneOrPart = u16(F.r_u32() & 0xffff);
            fSpeed = F.r_float();
            fAccrue = F.r_float();
            fFalloff = F.r_float();
            fPower = F.r_float();
            bone_mots.resize(F.fits(F.r_u32(), sizeof(u32)));
            string64 buf;
            for (auto bm_it = bone_mots.begin(); bm_it != bone_mots.end(); ++bm_it)
            {
                F.r_stringZ(buf, sizeof(buf));
                bm_it->SetName(buf);
                bm_it->m_Flags.assign((u8)F.r_u32());
                for (size_t ch = 0; ch < ctMaxChannel; ch++)
                {
                    bm_it->envs[ch] = xr_new<CEnvelope>();
                    bm_it->envs[ch]->Load_1(F);
                }
            }
        }
        else
        {
            if (vers >= 0x0006)
            {
                m_Flags.assign(F.r_u8());
                m_BoneOrPart = F.r_u16();
                fSpeed = F.r_float();
                fAccrue = F.r_float();
                fFalloff = F.r_float();
                fPower = F.r_float();
                bone_mots.resize(F.fits(F.r_u16(), 2 * sizeof(u8)));
                string64 buf;
                for (auto bm_it = bone_mots.begin(); bm_it != bone_mots.end(); ++bm_it)
                {
                    F.r_stringZ(buf, sizeof(buf));
                    bm_it->SetName(buf);
                    bm_it->m_Flags.assign(F.r_u8());
                    for (size_t ch = 0; ch < ctMaxChannel; ch++)
                    {
                        bm_it->envs[ch] = xr_new<CEnvelope>();
                        bm_it->envs[ch]->Load_2(F);
                    }
                }
            }
        }
    }
    if (vers >= 0x0007)
    {
        const size_t sz = F.fits(F.r_u32(), sizeof(u32));
        if (sz > 0)
        {
            marks.resize(sz);
            for (size_t i = 0; i < sz; ++i)
                marks[i].Load(&F);
        }
    }

    for (auto bm_it = bone_mots.begin(); bm_it != bone_mots.end(); ++bm_it)
        xr_strlwr(bm_it->name);
    return true;
}

void SAnimParams::Set(float start_frame, float end_frame, float fps)
{
    min_t = start_frame / fps;
    max_t = end_frame / fps;
}

void SAnimParams::Set(CCustomMotion* M)
{
    Set((float)M->FrameStart(), (float)M->FrameEnd(), M->FPS());
    t_current = min_t;
    tmp = t_current;
}
void SAnimParams::Update(float dt, float speed, bool loop)
{
    if (!bPlay)
        return;
    bWrapped = false;

    t_current += speed * dt;
    tmp = t_current;

    if (t_current > max_t)
    {
        bWrapped = true;
        if (loop)
        {
            float len = max_t - min_t;
            float k = float(iFloor((t_current - min_t) / len));
            t_current = t_current - k * len;
        }
        else
            t_current = max_t;

        tmp = t_current;
    }
}

//------------------------------------------------------------------------------
// Clip
//------------------------------------------------------------------------------
#define EOBJ_CLIP_VERSION 2
#define EOBJ_CLIP_VERSION_CHUNK 0x9000
#define EOBJ_CLIP_DATA_CHUNK 0x9001

void CClip::Save(IWriter& F)
{
    F.open_chunk(EOBJ_CLIP_VERSION_CHUNK);
    F.w_u16(EOBJ_CLIP_VERSION);
    F.close_chunk();

    F.open_chunk(EOBJ_CLIP_DATA_CHUNK);
    F.w_stringZ(name);
    for (size_t k = 0; k < 4; k++)
    {
        F.w_stringZ(cycles[k].name);
        F.w_u16(cycles[k].slot);
    }
    F.w_stringZ(fx.name);
    F.w_u16(fx.slot);
    F.w_float(fx_power);
    F.w_float(length);
    F.close_chunk();
}
//------------------------------------------------------------------------------

bool CClip::Load(IReader& F)
{
    R_ASSERT(F.find_chunk(EOBJ_CLIP_VERSION_CHUNK));
    u16 ver = F.r_u16();
    if (ver != EOBJ_CLIP_VERSION)
        return false;
    R_ASSERT(F.find_chunk(EOBJ_CLIP_DATA_CHUNK));
    F.r_stringZ(name);
    for (size_t k = 0; k < 4; k++)
    {
        F.r_stringZ(cycles[k].name);
        cycles[k].slot = F.r_u16();
    }
    F.r_stringZ(fx.name);
    fx.slot = F.r_u16();
    fx_power = F.r_float();
    length = F.r_float();
    return true;
}
//------------------------------------------------------------------------------

//------------------------------------------------------------------------------
