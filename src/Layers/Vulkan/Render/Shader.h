// Shader.h: interface for the CShader class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "r_constants.h"
#include "xrCore/xr_resource.h"

#include "SH_Atomic.h"
#include "SH_Texture.h"
#include "SH_RT.h"

namespace xray::render
{
using sh_list = xr_vector<shared_str>;
class CBlender_Compile;
class IBlender;
#define SHADER_PASSES_MAX 2

#pragma pack(push, 4)

//////////////////////////////////////////////////////////////////////////
struct STextureList : public xr_resource_flagged, public xr_vector<std::pair<u32, ref_texture>>
{
    using inherited_vec = xr_vector<std::pair<u32, ref_texture>>;
    STextureList() = default;
    ~STextureList();

    BOOL equal(const STextureList& base) const
    {
        if (size() != base.size())
            return FALSE;
        for (u32 cmp = 0; cmp < size(); cmp++)
        {
            if ((*this)[cmp].first != base[cmp].first)
                return FALSE;
            if ((*this)[cmp].second != base[cmp].second)
                return FALSE;
        }
        return TRUE;
    }
    virtual void clear();

    // Avoid using these functions.
    // If possible use precompiled texture list.
    u32 find_texture_stage(const shared_str& TexName) const;
};
using ref_texture_list = resptr_core<STextureList, resptr_base<STextureList>>;
//////////////////////////////////////////////////////////////////////////
struct SGeometry : public xr_resource_flagged
{
    ref_declaration dcl;
    VertexBufferHandle vb;
    IndexBufferHandle ib;
    u32 vb_stride;
    SGeometry() = default;
    ~SGeometry();
};

struct resptrcode_geom : public resptr_base<SGeometry>
{
    void create(const VertexElement* decl, VertexBufferHandle vb, IndexBufferHandle ib);
    void create(u32 FVF, VertexBufferHandle vb, IndexBufferHandle ib);
    void destroy() { _set(nullptr); }
    u32 stride() const { return _get()->vb_stride; }
};

using ref_geom = resptr_core<SGeometry, resptrcode_geom>;

//////////////////////////////////////////////////////////////////////////
// The shaders of the graphics stages, once for every set of them: passes that differ in their states, constants or
// textures alone share it.
struct SProgram : public xr_resource_flagged
{
    gvk::Program* sh{}; // null without a vertex shader
    ref_vs vs;
    ref_ps ps;
    ref_gs gs;
    ref_hs hs;
    ref_ds ds;
    bool tessellated{};

    SProgram() = default;
    ~SProgram();

    bool equal(const SProgram& other) const;
    // Lets go of the shaders, for a program that is being put together.
    void clear();
};
using ref_program = resptr_core<SProgram, resptr_base<SProgram>>;

//////////////////////////////////////////////////////////////////////////
// All that a pass binds, found when it is made: the program with the layout of its sets and the hash its pipelines are
// looked up by, the blocks and the slots of the constants, the slots of the textures. What the shaders declare is met by
// name there, the shaders of a mod like the others, and setting the pass looks nothing up.
struct SPass : public xr_resource_flagged
{
    ref_state state; // Generic state, like Z-Buffering, samplers, etc
    ref_program program;
    ref_cs cs; // a compute pass's alone: it runs instead of the program
    ref_ctable constants; // may be NULL

    ref_texture_list T;

    bool compute() const { return !!cs; }

    SPass() = default;
    ~SPass();

    bool equal(const SPass& other) const;
};
using ref_pass = resptr_core<SPass, resptr_base<SPass>>;

//////////////////////////////////////////////////////////////////////////
struct ShaderElement : public xr_resource_flagged
{
    struct Sflags
    {
        u32 iPriority : 2;
        u32 bStrictB2F : 1;
        u32 bEmissive : 1;
        u32 bDistort : 1;
        u32 bWmark : 1;
    };

    Sflags flags;
    svector<ref_pass, SHADER_PASSES_MAX> passes;

    ShaderElement();
    ~ShaderElement();
    BOOL equal(ShaderElement& S);
};
using ref_selement = resptr_core<ShaderElement, resptr_base<ShaderElement>>;

//////////////////////////////////////////////////////////////////////////
struct Shader : public xr_resource_flagged
{
    ref_selement E[6]; // 0=deffer, 1=norm_lod1(normal), 2=psm, 3=ssm, 4=dsm
    // How many textures had been unloaded when all of its own were last found loaded (da_texture_stream_there).
    mutable u32 whole_at{};
    // How its first texture returns the light of a lamp to the one who bears it (da_retro_sheet_of), 0: it does not.
    u16 retro{};
    Shader() = default;
    ~Shader();
    BOOL equal(Shader* S);
    BOOL equal(Shader* S, int index);
};

struct resptrcode_shader : public resptr_base<Shader>
{
    void create(LPCSTR s_shader = nullptr, LPCSTR s_textures = nullptr);
    void create(IBlender* B, LPCSTR s_shader = nullptr, LPCSTR s_textures = nullptr);
    void destroy() { _set(nullptr); }
};

using ref_shader = resptr_core<Shader, resptrcode_shader>;

// Every texture the passes bind, as often as they do.
template <typename Each>
void each_texture(const ShaderElement& element, Each&& each)
{
    for (const ref_pass& pass : element.passes)
    {
        if (!pass || !pass->T)
            continue;
        for (const auto& [stage, texture] : *pass->T)
            if (texture)
                each(*texture);
    }
}

template <typename Each>
void each_texture(const Shader& shader, Each&& each)
{
    for (const ref_selement& element : shader.E)
        if (element)
            each_texture(*element, each);
}

// Whether every pixel shader of the element is made for the scene's light (SPS::states_light).
inline bool states_light(const ShaderElement& element)
{
    for (const ref_pass& pass : element.passes)
    {
        const SPS* ps = pass->program ? pass->program->ps._get() : nullptr;
        if (ps && !ps->states_light)
            return false;
    }
    return true;
}

enum SE_R1
{
    SE_R1_NORMAL_HQ = 0, // high quality/detail
    SE_R1_NORMAL_LQ = 1, // normal or low quality
    SE_R1_LPOINT = 2, // add: point light
    SE_R1_LSPOT = 3, // add: spot light
    SE_R1_LMODELS = 4, // lighting info for models or shadowing from models
};

//#define SE_R2_NORMAL_HQ 0 // high quality/detail
//#define SE_R2_NORMAL_LQ 1 // low quality
//#define SE_R2_SHADOW 2 // shadow generation
//  E[3] - can use for night vision but need to extend SE_R1. Will need
//  Extra shader element.
//  E[4] - distortion or self illumination(self emission).
//  E[4] Can use for lightmap capturing.

#pragma pack(pop)
} // namespace xray::render
