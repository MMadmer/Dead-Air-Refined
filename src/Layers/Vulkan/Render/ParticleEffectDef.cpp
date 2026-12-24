#include "stdafx.h"
#pragma hdrstop

#include "ParticleEffectDef.h"
#include "da_fire.h"

namespace xray::render
{
//---------------------------------------------------------------------------
using namespace PS;

//------------------------------------------------------------------------------
// class CParticleEffectDef
//------------------------------------------------------------------------------
CPEDef::CPEDef()
{
    m_Frame.InitDefault();
    // velocity scale
    m_VelocityScale.set(0.f, 0.f, 0.f);
    // align to path
    m_APDefaultRotation.set(-PI_DIV_2, 0.f, 0.f);
    // flags
    m_Flags.zero();
}

void CPEDef::CreateShader()
{
    if (m_ShaderName.c_str() && m_TextureName.c_str())
    {
        m_CachedShader.create(m_ShaderName.c_str(), m_TextureName.c_str());
    }
    ResolveQuads();
}

// What makes the sprite of a shader disappear: less light where it is added to the picture, less coverage where it is
// laid over it. Any other blend, and none, has no colour that is nothing, and the sprite shrinks.
static u32 fade_of(const ref_shader& shader)
{
    const ref_selement& element = shader ? shader->E[SE_R2_NORMAL_HQ] : ref_selement{};
    if (!element || element->passes.empty() || !element->passes[0]->state)
        return ParticleQuadEffect::FadesSize;
    gvk::BlendDesc desc;
    StateUtils::ResetDescription(desc);
    element->passes[0]->state->state_code.UpdateDesc(desc);
    const auto& [on, source, destination, op, source_alpha, destination_alpha, op_alpha, mask] = desc.RenderTarget[0];
    if (!on || op != gvk::BLEND_OP_ADD)
        return ParticleQuadEffect::FadesSize;
    if (source == gvk::BLEND_SRC_ALPHA && (destination == gvk::BLEND_INV_SRC_ALPHA || destination == gvk::BLEND_ONE))
        return ParticleQuadEffect::FadesAlpha;
    if (source == gvk::BLEND_ONE && destination == gvk::BLEND_ONE)
        return ParticleQuadEffect::FadesColor;
    return ParticleQuadEffect::FadesSize;
}

void CPEDef::ResolveQuads()
{
    using Quads = ParticleQuadEffect;
    m_Quads = {};
    m_Quads.flags = fade_of(m_CachedShader);
    if (m_Flags.is(dfVelocityScale))
        m_Quads.velocity_scale.set(m_VelocityScale.x, m_VelocityScale.y);
    if (m_Flags.is(dfAlignToPath))
    {
        m_Quads.flags |= Quads::AlignedToPath;
        if (m_Flags.is(dfFaceAlign))
            m_Quads.flags |= Quads::MovingFacesWay;
        if (m_Flags.is(dfWorldAlign))
        {
            m_Quads.flags |= Quads::StillInPlane;
            Fmatrix plane;
            plane.setXYZ(m_APDefaultRotation);
            m_Quads.still_top = plane.k;
            m_Quads.still_right = plane.i;
        }
        else
            m_Quads.still_top.setHP(-m_APDefaultRotation.y, -m_APDefaultRotation.x);
    }
    m_Quads.frame_columns = u32(std::max(m_Frame.m_iFrameDimX, 1));
    m_Quads.frame_count = u32(std::max(m_Frame.m_iFrameCount, 1));
    if (m_Flags.is(dfFramed))
    {
        m_Quads.flags |= Quads::Framed;
        m_Quads.frame_size = m_Frame.m_fTexSize;
        if (m_Flags.is(dfAnimated) && m_Quads.frame_count > 1)
            m_Quads.flags |= Quads::Blended;
    }
}
void CPEDef::DestroyShader() { m_CachedShader.destroy(); }
void CPEDef::SetName(LPCSTR name) { m_Name = name; }

bool CPEDef::Looped() const
{
    if (m_DaFire.size())
    {
        const SDaFirePreset* preset = SDaFirePreset::find(m_DaFire);
        return preset && !preset->blast;
    }
    return !m_Behaviour.limited || m_Behaviour.time_limit < 0.f;
}

// What the flags turn on of the numbers read beside them.
void CPEDef::ResolveBehaviour()
{
    m_Behaviour.limited = m_Flags.is(dfTimeLimit);

    auto& flipbook = m_Behaviour.flipbook;
    flipbook.count = m_Frame.m_iFrameCount;
    flipbook.speed = m_Frame.m_fSpeed;
    flipbook.plays = m_Flags.is(dfFramed | dfAnimated);
    flipbook.random_start = m_Flags.is(dfRandomFrame);
    flipbook.random_way = m_Flags.is(dfAnimated | dfRandomPlayback);

    auto& collision = m_Behaviour.collision;
    collision.on = m_Flags.is(dfCollision);
    collision.objects = m_Flags.is(dfCollisionDyn);
    collision.deletes = m_Flags.is(dfCollisionDel);
}

//------------------------------------------------------------------------------
// I/O part
//------------------------------------------------------------------------------
BOOL CPEDef::Load(IReader& F)
{
    R_ASSERT(F.find_chunk(PED_CHUNK_VERSION));
    u16 version = F.r_u16();

    if (version != PED_VERSION)
        return FALSE;

    R_ASSERT(F.find_chunk(PED_CHUNK_NAME));
    F.r_stringZ(m_Name);

    R_ASSERT(F.find_chunk(PED_CHUNK_EFFECTDATA));
    m_Behaviour.max_particles = F.r_u32();

    {
        const size_t action_list = F.find_chunk(PED_CHUNK_ACTIONLIST);
        R_ASSERT(action_list);
        string256 why;
        if (!m_Behaviour.program.load({static_cast<const std::byte*>(F.pointer()), action_list}, why))
            Msg("! Particle effect '%s': its action list %s", m_Name.c_str(), why);
    }

    F.r_chunk_safe(PED_CHUNK_FLAGS, &m_Flags, sizeof(m_Flags));

    if (m_Flags.is(dfSprite))
    {
        R_ASSERT(F.find_chunk(PED_CHUNK_SPRITE));
        F.r_stringZ(m_ShaderName);
        F.r_stringZ(m_TextureName);
    }

    if (m_Flags.is(dfFramed))
    {
        R_ASSERT(F.find_chunk(PED_CHUNK_FRAME));
        F.r(&m_Frame, sizeof(SFrame));
    }

    if (m_Flags.is(dfTimeLimit))
    {
        R_ASSERT(F.find_chunk(PED_CHUNK_TIMELIMIT));
        m_Behaviour.time_limit = F.r_float();
    }

    if (m_Flags.is(dfCollision))
    {
        R_ASSERT(F.find_chunk(PED_CHUNK_COLLISION));
        m_Behaviour.collision.one_minus_friction = F.r_float();
        m_Behaviour.collision.resilience = F.r_float();
        m_Behaviour.collision.cutoffSqr = F.r_float();
    }

    if (m_Flags.is(dfVelocityScale))
    {
        R_ASSERT(F.find_chunk(PED_CHUNK_VEL_SCALE));
        F.r_fvector3(m_VelocityScale);
    }

    if (m_Flags.is(dfAlignToPath))
    {
        if (F.find_chunk(PED_CHUNK_ALIGN_TO_PATH))
        {
            F.r_fvector3(m_APDefaultRotation);
        }
    }

    ResolveBehaviour();
    return TRUE;
}

BOOL CPEDef::Load2(CInifile& ini)
{
    m_Behaviour.max_particles = ini.r_u32("_effect", "max_particles");
    m_Flags.assign(ini.r_u32("_effect", "flags"));

    if (m_Flags.is(dfSprite))
    {
        m_ShaderName = ini.r_string("sprite", "shader");
        m_TextureName = ini.r_string("sprite", "texture");
    }

    if (m_Flags.is(dfFramed))
    {
        m_Frame.m_fTexSize = ini.r_fvector2("frame", "tex_size");
        m_Frame.reserved = ini.r_fvector2("frame", "reserved");
        m_Frame.m_iFrameDimX = ini.r_s32("frame", "dim_x");
        m_Frame.m_iFrameCount = ini.r_s32("frame", "frame_count");
        m_Frame.m_fSpeed = ini.r_float("frame", "speed");
    }

    if (m_Flags.is(dfTimeLimit))
    {
        m_Behaviour.time_limit = ini.r_float("timelimit", "value");
    }

    if (m_Flags.is(dfCollision))
    {
        m_Behaviour.collision.one_minus_friction = ini.r_float("collision", "one_minus_friction");
        m_Behaviour.collision.resilience = ini.r_float("collision", "collide_resilence");
        m_Behaviour.collision.cutoffSqr = ini.r_float("collision", "collide_sqr_cutoff");
    }

    if (m_Flags.is(dfVelocityScale))
    {
        m_VelocityScale = ini.r_fvector3("velocity_scale", "value");
    }

    if (m_Flags.is(dfAlignToPath))
    {
        m_APDefaultRotation = ini.r_fvector3("align_to_path", "default_rotation");
    }
    if (ini.section_exist("actions") && !LoadActions2(ini))
        return FALSE;

    ResolveBehaviour();
    return TRUE;
}

// [actions] of a loose file: `size`, then the bytes of the effect's PED_CHUNK_ACTIONLIST in hex, split over
// data_0000, data_0001, ... in order: the effect emits what the archive's would. A list the game cannot take whole
// is refused with the file.
bool CPEDef::LoadActions2(const CInifile& ini)
{
    constexpr pcstr section = "actions";
    const auto refuse = [this](pcstr why) {
        Msg("! Loose particle effect '%s': [actions] %s", m_Name.c_str(), why);
        return false;
    };

    pcstr size_text = ini.line_exist(section, "size") ? ini.r_string(section, "size") : nullptr;
    if (!size_text || !*size_text)
        return refuse("has no size");
    char* end = nullptr;
    const unsigned long long declared = strtoull(size_text, &end, 10);
    if (*end || !isdigit(u8(*size_text)) || declared > 16 * 1024 * 1024)
        return refuse("has a size that is no byte count");

    const auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    };

    xr_vector<u8> bytes;
    bytes.reserve(size_t(declared));
    string256 why;
    u32 line = 0;
    for (; bytes.size() < declared; ++line)
    {
        string32 key;
        xr_sprintf(key, "data_%04u", line);
        pcstr hex = ini.line_exist(section, key) ? ini.r_string(section, key) : nullptr;
        if (!hex || !*hex)
        {
            xr_sprintf(why, "ends before %s: %zu of its %llu bytes", key, bytes.size(), declared);
            return refuse(why);
        }
        for (pcstr c = hex; *c; c += 2)
        {
            const int high = nibble(c[0]);
            const int low = c[1] ? nibble(c[1]) : -1;
            if (high < 0 || low < 0)
            {
                xr_sprintf(why, "%s is no even run of hex digits", key);
                return refuse(why);
            }
            bytes.push_back(u8(high << 4 | low));
        }
    }
    string32 next;
    xr_sprintf(next, "data_%04u", line);
    if (bytes.size() != declared || ini.line_exist(section, next))
    {
        xr_sprintf(why, "holds more than its size of %llu bytes", declared);
        return refuse(why);
    }

    m_loose_actions = {u32(bytes.size()), crc32(bytes.data(), u32(bytes.size()))};
    return m_Behaviour.program.load(std::as_bytes(std::span(bytes)), why) || refuse(why);
}
} // namespace xray::render
