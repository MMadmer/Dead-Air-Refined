#pragma once

#include "ParticleQuads.h"
#include "Shader.h"

#include "xrParticles/particle_effect.h"

namespace xray::render
{
namespace PS
{
struct SFrame
{
    Fvector2 m_fTexSize;
    Fvector2 reserved;
    int m_iFrameDimX;
    int m_iFrameCount;
    float m_fSpeed;

    void InitDefault()
    {
        m_fTexSize.set(32.f / 256.f, 64.f / 128.f);
        m_iFrameDimX = 8;
        m_iFrameCount = 16;
        m_fSpeed = 24.f;
    }

    void CalculateTC(int frame, Fvector2& lt, Fvector2& rb) const
    {
        lt.x = frame % m_iFrameDimX * m_fTexSize.x;
        lt.y = frame / m_iFrameDimX * m_fTexSize.y;
        rb.x = lt.x + m_fTexSize.x;
        rb.y = lt.y + m_fTexSize.y;
    }
};

class CPEDef
{
public:
    enum
    {
        dfSprite = 1 << 0,
        //dfObject = (1 << 1),
        dfFramed = 1 << 10,
        dfAnimated = 1 << 11,
        dfRandomFrame = 1 << 12,
        dfRandomPlayback = 1 << 13,
        dfTimeLimit = 1 << 14,
        dfAlignToPath = 1 << 15,
        dfCollision = 1 << 16,
        dfCollisionDel = 1 << 17,
        dfVelocityScale = 1 << 18,
        dfCollisionDyn = 1 << 19,
        dfWorldAlign = 1 << 20,
        dfFaceAlign = 1 << 21,
        dfCulling = 1 << 22,
        dfCullCCW = 1 << 23,
    };
    shared_str m_Name;
    Flags32 m_Flags;
    // texture
    shared_str m_ShaderName;
    shared_str m_TextureName;
    ref_shader m_CachedShader;
    SFrame m_Frame;
    // How its particles behave: one program for all its effects. The share of the wind is the library's to say
    // (CPSLibrary::ResolveWindScales, the [particle_wind] rules).
    particles::Behaviour m_Behaviour;
    // The shader-fire preset this effect is drawn with instead of its sprites (empty = a
    // sprite effect, "off" = draws nothing). Not serialised: resolved by the library from
    // [shader_fire] (CPSLibrary::ResolveShaderFire).
    shared_str m_DaFire;
    Fvector m_VelocityScale; // velocity scale
    Fvector m_APDefaultRotation; // align to path
    // Of the [actions] of a loose file.
    struct
    {
        u32 bytes, crc;
    } m_loose_actions{};
    // The same of its sprites for the pass that makes them. CreateShader fills it in.
    ParticleQuadEffect m_Quads{};

    CPEDef();

    void SetName(LPCSTR name);
    pcstr Name() const { return m_Name.c_str(); }
    // An effect that plays until it is stopped.
    bool Looped() const;
    void CreateShader();
    void DestroyShader();

    BOOL Load(IReader& F);
    BOOL Load2(CInifile& ini);

private:
    // the compiled action list a loose file carries in [actions]; false, with a line, when it is malformed
    bool LoadActions2(const CInifile& ini);
    void ResolveBehaviour();
    void ResolveQuads();
};
}
#define PED_VERSION 0x0001
#define PED_CHUNK_VERSION 0x0001
#define PED_CHUNK_NAME 0x0002
#define PED_CHUNK_EFFECTDATA 0x0003
#define PED_CHUNK_ACTIONLIST 0x0004
#define PED_CHUNK_FLAGS 0x0005
#define PED_CHUNK_FRAME 0x0006
#define PED_CHUNK_SPRITE 0x0007
#define PED_CHUNK_TIMELIMIT 0x0008
#define PED_CHUNK_TIMELIMIT2 0x0009
#define PED_CHUNK_SOURCETEXT_ 0x0020 // obsolete
#define PED_CHUNK_COLLISION 0x0021
#define PED_CHUNK_VEL_SCALE 0x0022
#define PED_CHUNK_EDATA 0x0024
#define PED_CHUNK_ALIGN_TO_PATH 0x0025
//---------------------------------------------------------------------------
} // namespace xray::render
