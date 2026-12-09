#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Render/ResourceManager.h"
#include "xrCore/xrPool.h"
#include "Layers/Vulkan/Render/r_constants.h"
#include "Layers/Vulkan/Backend/dx11ConstantBuffer.h"

#include "gvk_shader.h"

namespace xray::render::RENDER_NAMESPACE
{
namespace gs = gvk::shader;

BOOL R_constant_table::parseConstants(const gs::ConstantBuffer& buffer, u32 destination)
{
    for (const gs::Member& member : buffer.members)
    {
        // The members of a structure follow it; the engine's buffers hold none (a structure is refused below).
        if (member.parent >= 0)
            continue;

        // Name
        LPCSTR name = member.name.c_str();

        // Type
        // A bool member reads as uint in SPIR-V (no other uint lives in the engine's buffers), min16float as float.
        u16 type = u16(-1);
        switch (member.type)
        {
        case gs::ScalarType::Float: type = RC_float; break;
        case gs::ScalarType::Bool:
        case gs::ScalarType::UInt: type = RC_bool; break;
        case gs::ScalarType::Int: type = RC_int; break;
        default: fatal("R_constant_table::parse: unexpected shader variable type.");
        }

        // Rindex,Rcount
        //  Used as byte offset in constant buffer
        VERIFY(member.offset < 0x10000);
        u16 r_index = u16(member.offset);
        u16 r_type = u16(-1);

        // TypeInfo + class
        switch (member.cls)
        {
        case gs::TypeClass::Scalar: r_type = RC_1x1; break;
        case gs::TypeClass::Vector:
        {
            switch (member.columns)
            {
            case 4: r_type = RC_1x4; break;
            case 3: r_type = RC_1x3; break;
            case 2: r_type = RC_1x2; break;
            default: fatal("Vector: 1 components is scalar - there is special case for this!!!!!"); break;
            }
        }
        break;
        case gs::TypeClass::MatrixRows:
        {
            switch (member.columns)
            {
            case 4:
                switch (member.rows)
                {
                case 2: r_type = RC_2x4; break;
                case 3: r_type = RC_3x4; break;
                case 4: r_type = RC_4x4; break;
                default: fatal("MATRIX_ROWS: unsupported number of Rows"); break;
                }
                break;
            default: fatal("MATRIX_ROWS: unsupported number of Columns"); break;
            }
        }
        break;
        case gs::TypeClass::MatrixColumns: fatal("Pclass MATRIX_COLUMNS unsupported"); break;
        case gs::TypeClass::Struct: fatal("Pclass D3DXPC_STRUCT unsupported"); break;
        default: continue;
        }

        // We have determined all valuable info, search if constant already created
        ref_constant C = get(name);
        if (!C)
        {
            C = table.emplace_back(xr_new<R_constant>());
            C->name = name;
            C->destination = destination;
            C->type = type;
            R_constant_load& L = C->get_load(destination);
            L.index = r_index;
            L.cls = r_type;
        }
        else
        {
            C->destination |= destination;
            VERIFY(C->type == type);
            R_constant_load& L = C->get_load(destination);
            L.index = r_index;
            L.cls = r_type;
        }
    }
    return TRUE;
}

BOOL R_constant_table::parseResources(const gs::Reflection& reflection, u32 destination)
{
    for (const gs::Resource& resource : reflection.resources)
    {
        // Another view of a buffer (da_raw_buffer.h) and the bindless arrays are no slots of the engine's.
        if (resource.aliasOf >= 0 || resource.set != 0 || resource.reg == gs::kNoRegister)
            continue;

        u16 type = 0;

        switch (resource.kind)
        {
        case gs::ResourceKind::Texture:
        case gs::ResourceKind::TypedBuffer: type = RC_dx11texture; break;
        case gs::ResourceKind::Sampler: type = RC_sampler; break;
        case gs::ResourceKind::RWTexture:
        case gs::ResourceKind::RWTypedBuffer: type = RC_dx11UAV; break;
        default: continue;
        }

        VERIFY(resource.count == 1);

        u16 r_index = u16(-1);

        if (destination & RC_dest_pixel)
        {
            r_index = u16(resource.reg + CTexture::rstPixel);
        }
        else if (destination & RC_dest_vertex)
        {
            r_index = u16(resource.reg + CTexture::rstVertex);
        }
        else if (destination & RC_dest_geometry)
        {
            r_index = u16(resource.reg + CTexture::rstGeometry);
        }
        else if (destination & RC_dest_hull)
        {
            r_index = u16(resource.reg + CTexture::rstHull);
        }
        else if (destination & RC_dest_domain)
        {
            r_index = u16(resource.reg + CTexture::rstDomain);
        }
        else if (destination & RC_dest_compute)
        {
            r_index = u16(resource.reg + CTexture::rstCompute);
        }
        else
        {
            VERIFY(0);
        }

        pcstr name = resource.name.c_str();
        ref_constant C = get(name, dx9compatibility ? type : u16(-1));
        if (!C)
        {
            C = table.emplace_back(xr_new<R_constant>());
            C->name = name;
            C->destination = RC_dest_sampler;
            C->type = type;
            R_constant_load& L = C->samp;
            L.index = r_index;
            L.cls = type;
        }
        else
        {
            R_ASSERT(C->destination == RC_dest_sampler);
            R_ASSERT(C->type == type);
            R_constant_load& L = C->samp;
            R_ASSERT(L.index == r_index);
            R_ASSERT(L.cls == type);
        }
    }
    return TRUE;
}

IC u32 dest_to_shift_value(u32 destination)
{
    switch (destination & 0xFF)
    {
    case RC_dest_vertex: return RC_dest_vertex_cb_index_shift;
    case RC_dest_pixel: return RC_dest_pixel_cb_index_shift;
    case RC_dest_geometry: return RC_dest_geometry_cb_index_shift;
    case RC_dest_hull: return RC_dest_hull_cb_index_shift;
    case RC_dest_domain: return RC_dest_domain_cb_index_shift;
    case RC_dest_compute: return RC_dest_compute_cb_index_shift;
    default: FATAL("invalid enumeration for shader");
    }
    return 0;
}

IC u32 dest_to_cbuf_type(u32 destination)
{
    switch (destination & 0xFF)
    {
    case RC_dest_vertex: return CB_BufferVertexShader;
    case RC_dest_pixel: return CB_BufferPixelShader;
    case RC_dest_geometry: return CB_BufferGeometryShader;
    case RC_dest_hull: return CB_BufferHullShader;
    case RC_dest_domain: return CB_BufferDomainShader;
    case RC_dest_compute: return CB_BufferComputeShader;
    default: FATAL("invalid enumeration for shader");
    }
    return 0;
}


BOOL R_constant_table::parse(const gs::Reflection& reflection, u32 destination)
{
    if (!reflection.cbuffers.empty())
    {
        for (int id = 0; id < R__NUM_CONTEXTS; ++id)
        {
            m_CBTable[id].reserve(reflection.cbuffers.size());
        }
        // The buffers in binding order; the slot is the register.
        for (const gs::ConstantBuffer& buffer : reflection.cbuffers)
        {
            // Structured and byte-address buffers have no members the constant table can bind.
            const gs::ResourceKind kind = buffer.resource < reflection.resources.size() ?
                reflection.resources[buffer.resource].kind :
                gs::ResourceKind::StructuredBuffer;
            if (kind != gs::ResourceKind::ConstantBuffer && kind != gs::ResourceKind::TextureBuffer)
                continue;
            if (buffer.set != 0 || buffer.reg == gs::kNoRegister)
                continue;
            const u32 slot = buffer.reg;
            //  Encode buffer index into destination
            u32 updatedDest = destination;
            updatedDest |= slot << dest_to_shift_value(destination);

            //  Encode bind dest (pixel/vertex buffer) and bind point index
            u32 uiBufferIndex = slot;
            uiBufferIndex |= dest_to_cbuf_type(destination);

            parseConstants(buffer, updatedDest);
            for (int id = 0; id < R__NUM_CONTEXTS; ++id)
            {
                ref_cbuffer tempBuffer = RImplementation.Resources->_CreateConstantBuffer(id, buffer, u32(kind));
                m_CBTable[id].push_back(cb_table_record(uiBufferIndex, tempBuffer));
            }
        }
    }

    parseResources(reflection, destination);

    std::sort(table.begin(), table.end(), [](const ref_constant& C1, const ref_constant& C2)
    {
        return xr_strcmp(C1->name, C2->name) < 0;
    });
    rebuildConstantBufferBindings();
    refresh_cached_lookups();
    return TRUE;
}
} // namespace xray::render::RENDER_NAMESPACE
