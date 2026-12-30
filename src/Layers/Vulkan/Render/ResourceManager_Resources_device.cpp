#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Render/ResourceManager.h"
#include "Layers/Vulkan/Render/tss.h"
#include "Layers/Vulkan/Render/Blender.h"
#include "Layers/Vulkan/Render/Blender_Recorder.h"
#include "Layers/Vulkan/Backend/BufferUtils.h"
#include "ConstantBuffer.h"
#include "Layers/Vulkan/Render/ShaderResourceTraits.h"
#include "Layers/Vulkan/Shader/gvk_shader.h"

namespace xray::render
{
//--------------------------------------------------------------------------------------------------------------
SProgram* CResourceManager::_CreateProgram(const SProgram& proto)
{
    const void* const parts[] = {proto.vs._get(), proto.ps._get(), proto.gs._get(), proto.hs._get(), proto.ds._get()};
    const u64 content = xr_hash_bytes(parts, sizeof(parts));
    if (SProgram* program = v_programs.find(content, [&](const SProgram& other) { return other.equal(proto); }))
        return program;

    SProgram* program = xr_new<SProgram>();
    program->vs = proto.vs;
    program->ps = proto.ps;
    program->gs = proto.gs;
    program->hs = proto.hs;
    program->ds = proto.ds;

    // A stage without a shader is none at all or the shader "null".
    const auto shader = [](const auto& stage) { return stage ? stage->sh : nullptr; };
    const gvk::ProgramDesc desc{shader(proto.vs), shader(proto.ps), shader(proto.gs), shader(proto.hs), shader(proto.ds)};
    program->tessellated = desc.hs || desc.ds;
    if (desc.vs)
        CHK_DX(HW.pDevice->CreateProgram(desc, &program->sh));

    return v_programs.add(content, program);
}

//--------------------------------------------------------------------------------------------------------------
SPass* CResourceManager::_CreatePass(const SPass& proto)
{
    const void* const parts[] = {proto.state._get(), proto.program._get(), proto.cs._get(), proto.constants._get(),
        proto.T._get()};
    const u64 content = xr_hash_bytes(parts, sizeof(parts));
    if (SPass* pass = v_passes.find(content, [&](const SPass& other) { return other.equal(proto); }))
        return pass;

    SPass* P = xr_new<SPass>();
    P->state = proto.state;
    P->program = proto.program;
    P->cs = proto.cs;
    P->constants = proto.constants;
    P->T = proto.T;

    return v_passes.add(content, P);
}

void CResourceManager::ForgetShadersOf(u32 settings)
{
    ForgetShaders<SVS>(settings);
    ForgetShaders<SPS>(settings);
    ForgetShaders<SGS>(settings);
    ForgetShaders<SHS>(settings);
    ForgetShaders<SDS>(settings);
    ForgetShaders<SCS>(settings);
}

//--------------------------------------------------------------------------------------------------------------
SVS* CResourceManager::_CreateVS(cpcstr shader, u32 flags /*= 0*/)
{
    string_path name;
    xr_strcpy(name, shader);
    if (RImplementation.m_skinning)
        xr_strcat(name, "_0");

    return CreateShader<SVS>(name, shader, flags);
}

void CResourceManager::_DeleteVS(const SVS* vs)
{
    // "null" and a mesh stage that failed to compile have no input signature.
    if (DestroyShader(vs) && vs->signature)
    {
        for (const auto& iDecl : v_declarations)
        {
            // The layout cache is split per context, purge the dying signature from each one.
            for (u32 ctx = 0; ctx < R__NUM_CONTEXTS; ++ctx)
            {
                auto& layouts = iDecl->vs_to_layout[ctx];

                const auto iLayout = layouts.find(&vs->signature->signature);
                if (iLayout != layouts.end())
                {
                    //	Release vertex layout
                    _RELEASE(iLayout->second);
                    layouts.erase(iLayout);
                }
            }
        }
    }
}

//--------------------------------------------------------------------------------------------------------------
SPS* CResourceManager::_CreatePS(LPCSTR Name, u32 flags /*= 0*/) { return CreateShader<SPS>(Name, nullptr, flags); }
void CResourceManager::_DeletePS(const SPS* ps) { DestroyShader(ps); }

//--------------------------------------------------------------------------------------------------------------
SGS* CResourceManager::_CreateGS(LPCSTR Name, u32 flags /*= 0*/) { return CreateShader<SGS>(Name, nullptr, flags); }
void CResourceManager::_DeleteGS(const SGS* GS) { DestroyShader(GS); }

SHS* CResourceManager::_CreateHS(LPCSTR Name, u32 flags /*= 0*/) { return CreateShader<SHS>(Name, nullptr, flags); }
void CResourceManager::_DeleteHS(const SHS* HS) { DestroyShader(HS); }

SDS* CResourceManager::_CreateDS(LPCSTR Name, u32 flags /*= 0*/) { return CreateShader<SDS>(Name, nullptr, flags); }
void CResourceManager::_DeleteDS(const SDS* DS) { DestroyShader(DS); }

SCS* CResourceManager::_CreateCS(LPCSTR Name, u32 flags /*= 0*/) { return CreateShader<SCS>(Name, nullptr, flags); }
void CResourceManager::_DeleteCS(const SCS* CS) { DestroyShader(CS); }

//--------------------------------------------------------------------------------------------------------------

SDeclaration* CResourceManager::_CreateDecl(const gvk::VertexElement* dcl)
{
    // Search equal code
    for (SDeclaration* D : v_declarations)
    {
        if (dcl_equal(dcl, &D->dcl_code.front()))
            return D;
    }

    // Create _new
    SDeclaration* D = v_declarations.emplace_back(xr_new<SDeclaration>());
    u32 dcl_size = GetDeclLength(dcl) + 1;
    D->dcl_code.assign(dcl, dcl + dcl_size);
    ConvertVertexDeclaration(D->dcl_code, D->input_elements);
    D->dwFlags |= xr_resource_flagged::RF_REGISTERED;

    return D;
}

//--------------------------------------------------------------------------------------------------------------
CConstantBuffer* CResourceManager::_CreateConstantBuffer(const gvk::shader::ConstantBuffer& table, u32 kind)
{
    CConstantBuffer* pTempBuffer = xr_new<CConstantBuffer>(table, kind);

    for (CConstantBuffer* buf : v_constant_buffer)
    {
        if (pTempBuffer->Similar(*buf))
        {
            xr_delete(pTempBuffer);
            return buf;
        }
    }

    pTempBuffer->dwFlags |= xr_resource_flagged::RF_REGISTERED;
    v_constant_buffer.emplace_back(pTempBuffer);
    return pTempBuffer;
}

void CResourceManager::_DeleteConstantBuffer(const CConstantBuffer* pBuffer)
{
    if (0 == (pBuffer->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (reclaim(v_constant_buffer, pBuffer))
        return;
    Msg("! ERROR: Failed to find compiled constant buffer");
}

//--------------------------------------------------------------------------------------------------------------
SInputSignature* CResourceManager::_CreateInputSignature(const void* container, size_t size)
{
    gvk::shader::ContainerView view;
    std::string error;
    if (!gvk::shader::ReadContainer(container, size, view, error))
        return nullptr;
    // Vertex shaders that read the same inputs share one signature, and with it their input layouts.
    xr_vector<u8> key;
    const auto put = [&key](const void* data, size_t bytes) {
        key.insert(key.end(), static_cast<const u8*>(data), static_cast<const u8*>(data) + bytes);
    };
    for (const gvk::shader::Signature& input : view.reflection.inputs)
    {
        put(input.semantic.c_str(), input.semantic.size() + 1);
        const u32 fields[] = {input.index, input.location, input.locations, input.components, u32(input.type),
            u32(input.systemValue)};
        put(fields, sizeof(fields));
    }

    for (SInputSignature* sign : v_input_signature)
    {
        if (sign->key == key)
            return sign;
    }

    SInputSignature* pSign = v_input_signature.emplace_back(xr_new<SInputSignature>(container, size, std::move(key)));
    pSign->dwFlags |= xr_resource_flagged::RF_REGISTERED;

    return pSign;
}

void CResourceManager::_DeleteInputSignature(const SInputSignature* pSignature)
{
    if (0 == (pSignature->dwFlags & xr_resource_flagged::RF_REGISTERED))
        return;
    if (reclaim(v_input_signature, pSignature))
        return;
    Msg("! ERROR: Failed to find input signature");
}
} // namespace xray::render
