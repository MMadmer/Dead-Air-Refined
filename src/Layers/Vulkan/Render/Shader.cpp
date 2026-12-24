// Shader.cpp: implementation of the CShader class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include "Shader.h"
#include "ResourceManager.h"

namespace xray::render
{
// XXX: render scripts should call these destructors before resource manager gets destroyed
STextureList::~STextureList() { RImplementation.Resources->_DeleteTextureList(this); }
SProgram::~SProgram()
{
    RImplementation.Resources->_DeleteProgram(this);
    _RELEASE(sh);
}
SPass::~SPass() { RImplementation.Resources->_DeletePass(this); }
ShaderElement::~ShaderElement() { RImplementation.Resources->_DeleteElement(this); }
SGeometry::~SGeometry() { RImplementation.Resources->DeleteGeom(this); }
Shader::~Shader() { RImplementation.Resources->Delete(this); }
//////////////////////////////////////////////////////////////////////////
void resptrcode_shader::create(LPCSTR s_shader, LPCSTR s_textures)
{
    _set(RImplementation.Resources->Create(s_shader, s_textures));
}
void resptrcode_shader::create(IBlender* B, LPCSTR s_shader, LPCSTR s_textures)
{
    _set(RImplementation.Resources->Create(B, s_shader, s_textures));
}

//////////////////////////////////////////////////////////////////////////
void resptrcode_geom::create(u32 FVF, VertexBufferHandle vb, IndexBufferHandle ib)
{
    _set(RImplementation.Resources->CreateGeom(FVF, vb, ib));
}

void resptrcode_geom::create(const VertexElement* decl, VertexBufferHandle vb, IndexBufferHandle ib)
{
    _set(RImplementation.Resources->CreateGeom(decl, vb, ib));
}


//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
bool SProgram::equal(const SProgram& other) const
{
    return vs == other.vs && ps == other.ps && gs == other.gs && hs == other.hs && ds == other.ds;
}

void SProgram::clear()
{
    vs = nullptr;
    ps = nullptr;
    gs = nullptr;
    hs = nullptr;
    ds = nullptr;
}

bool SPass::equal(const SPass& other) const
{
    if (state != other.state)
        return false;
    if (program != other.program)
        return false;
    if (cs != other.cs)
        return false;
    if (constants != other.constants)
        return false; // is this nessesary??? (ps+vs already combines)

    if (T != other.T)
        return false;
    return true;
}

//
ShaderElement::ShaderElement()
{
    flags.iPriority = 1;
    flags.bStrictB2F = FALSE;
    flags.bEmissive = FALSE;
    flags.bDistort = FALSE;
    flags.bWmark = FALSE;
}

BOOL ShaderElement::equal(ShaderElement& S)
{
    if (flags.iPriority != S.flags.iPriority)
        return FALSE;
    if (flags.bStrictB2F != S.flags.bStrictB2F)
        return FALSE;
    if (flags.bEmissive != S.flags.bEmissive)
        return FALSE;
    if (flags.bWmark != S.flags.bWmark)
        return FALSE;
    if (flags.bDistort != S.flags.bDistort)
        return FALSE;
    if (passes.size() != S.passes.size())
        return FALSE;
    for (u32 p = 0; p < passes.size(); p++)
        if (passes[p] != S.passes[p])
            return FALSE;
    return TRUE;
}

BOOL Shader::equal(Shader* S, int index)
{
    if(nullptr == E[index] && nullptr == S->E[index])
        return TRUE;
    if(nullptr == E[index] || nullptr == S->E[index])
        return FALSE;

    return E[index]->equal(*S->E[index]);
}

BOOL Shader::equal(Shader* S)
{
    for (int i = 0; i < 5; i++)
    {
        if (!equal(S, i))
            return FALSE;
    }
    return TRUE;
}

void STextureList::clear()
{
    iterator it = begin();
    iterator it_e = end();
    for (; it != it_e; ++it)
        (*it).second.destroy();

    erase(begin(), end());
}

u32 STextureList::find_texture_stage(const shared_str& TexName, bool warnIfMissing /*= true*/) const
{
    for (const auto& [stage, texture] : *this)
    {
        if (!texture)
            continue;
        if (texture->cName == TexName)
            return stage;
    }

    if (!warnIfMissing)
        return u32(-1);
    VERIFY3(false, "Couldn't find texture stage", TexName.c_str());
    return 0;
}

void STextureList::create_texture(u32 stage, pcstr textureName, bool overrideIfExists)
{
    for (auto& loader : *this)
    {
        if (loader.first == stage && (!loader.second || overrideIfExists))
        {
            //  Assign correct texture
            loader.second.create(textureName);
        }
    }
}
} // namespace xray::render
