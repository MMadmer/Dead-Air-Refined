// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The reflection of a DXIL twin, read through DXC's reflection interface (IDxcUtils::CreateReflection ->
// ID3D12ShaderReflection) the way the renderer reads it today (R_constants, dx11ConstantBuffer, r4_shaders.cpp), and
// put in the library's terms so that it can be compared with the reflection of the SPIR-V. The tool is the one place
// that still reads a DXIL twin; the renderer does not.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <d3d12shader.h>
#include <dxcapi.h>

#include "pack_convert.h"

#include <cctype>

namespace pack_convert
{
namespace
{
using namespace gvk::shader;

DxcCreateInstanceProc g_create = nullptr;

template <class T>
void ReleaseCom(T*& p)
{
    if (p)
        p->Release();
    p = nullptr;
}

std::string Upper(const char* text)
{
    std::string out = text ? text : "";
    for (char& c : out)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

ScalarType VariableType(D3D_SHADER_VARIABLE_TYPE type)
{
    switch (type)
    {
    case D3D_SVT_BOOL: return ScalarType::Bool;
    case D3D_SVT_INT: return ScalarType::Int;
    case D3D_SVT_UINT: return ScalarType::UInt;
    case D3D_SVT_FLOAT: return ScalarType::Float;
    case D3D_SVT_DOUBLE: return ScalarType::Double;
    case D3D_SVT_FLOAT16:
    case D3D_SVT_MIN16FLOAT:
    case D3D_SVT_MIN10FLOAT: return ScalarType::Half;
    case D3D_SVT_INT16:
    case D3D_SVT_MIN16INT:
    case D3D_SVT_MIN12INT: return ScalarType::Int16;
    case D3D_SVT_UINT16:
    case D3D_SVT_MIN16UINT: return ScalarType::UInt16;
    case D3D_SVT_INT64: return ScalarType::Int64;
    case D3D_SVT_UINT64: return ScalarType::UInt64;
    default: return ScalarType::Void;
    }
}

TypeClass VariableClass(D3D_SHADER_VARIABLE_CLASS cls)
{
    switch (cls)
    {
    case D3D_SVC_VECTOR: return TypeClass::Vector;
    case D3D_SVC_MATRIX_ROWS: return TypeClass::MatrixRows;
    case D3D_SVC_MATRIX_COLUMNS: return TypeClass::MatrixColumns;
    case D3D_SVC_STRUCT: return TypeClass::Struct;
    default: return TypeClass::Scalar;
    }
}

ScalarType ComponentType(D3D_REGISTER_COMPONENT_TYPE type)
{
    switch (type)
    {
    case D3D_REGISTER_COMPONENT_UINT32: return ScalarType::UInt;
    case D3D_REGISTER_COMPONENT_SINT32: return ScalarType::Int;
    case D3D_REGISTER_COMPONENT_FLOAT32: return ScalarType::Float;
    case D3D_REGISTER_COMPONENT_UINT16: return ScalarType::UInt16;
    case D3D_REGISTER_COMPONENT_SINT16: return ScalarType::Int16;
    case D3D_REGISTER_COMPONENT_FLOAT16: return ScalarType::Half;
    case D3D_REGISTER_COMPONENT_UINT64: return ScalarType::UInt64;
    case D3D_REGISTER_COMPONENT_SINT64: return ScalarType::Int64;
    case D3D_REGISTER_COMPONENT_FLOAT64: return ScalarType::Double;
    default: return ScalarType::Void;
    }
}

SystemValue SystemValueOf(D3D_NAME name)
{
    switch (name)
    {
    case D3D_NAME_FINAL_QUAD_EDGE_TESSFACTOR:
    case D3D_NAME_FINAL_TRI_EDGE_TESSFACTOR:
    case D3D_NAME_FINAL_LINE_DETAIL_TESSFACTOR: return SystemValue::TessFactor;
    case D3D_NAME_FINAL_QUAD_INSIDE_TESSFACTOR:
    case D3D_NAME_FINAL_TRI_INSIDE_TESSFACTOR:
    case D3D_NAME_FINAL_LINE_DENSITY_TESSFACTOR: return SystemValue::InsideTessFactor;
    default: return SystemValue(uint32_t(name));
    }
}

Dimension DimensionOf(D3D_SRV_DIMENSION dimension)
{
    switch (dimension)
    {
    case D3D_SRV_DIMENSION_BUFFER:
    case D3D_SRV_DIMENSION_BUFFEREX: return Dimension::Buffer;
    case D3D_SRV_DIMENSION_TEXTURE1D: return Dimension::Texture1D;
    case D3D_SRV_DIMENSION_TEXTURE1DARRAY: return Dimension::Texture1DArray;
    case D3D_SRV_DIMENSION_TEXTURE2D: return Dimension::Texture2D;
    case D3D_SRV_DIMENSION_TEXTURE2DARRAY: return Dimension::Texture2DArray;
    case D3D_SRV_DIMENSION_TEXTURE2DMS: return Dimension::Texture2DMS;
    case D3D_SRV_DIMENSION_TEXTURE2DMSARRAY: return Dimension::Texture2DMSArray;
    case D3D_SRV_DIMENSION_TEXTURE3D: return Dimension::Texture3D;
    case D3D_SRV_DIMENSION_TEXTURECUBE: return Dimension::TextureCube;
    case D3D_SRV_DIMENSION_TEXTURECUBEARRAY: return Dimension::TextureCubeArray;
    default: return Dimension::None;
    }
}

ScalarType ReturnType(D3D_RESOURCE_RETURN_TYPE type)
{
    switch (type)
    {
    case D3D_RETURN_TYPE_UNORM:
    case D3D_RETURN_TYPE_SNORM:
    case D3D_RETURN_TYPE_FLOAT: return ScalarType::Float;
    case D3D_RETURN_TYPE_SINT: return ScalarType::Int;
    case D3D_RETURN_TYPE_UINT: return ScalarType::UInt;
    case D3D_RETURN_TYPE_DOUBLE: return ScalarType::Double;
    default: return ScalarType::Void;
    }
}

// The resource of a binding description; false for one the comparison does not take.
bool ResourceOf(const D3D12_SHADER_INPUT_BIND_DESC& b, Resource& r)
{
    r.name = b.Name ? b.Name : "";
    r.set = b.Space;
    r.reg = b.BindPoint;
    r.count = b.BindCount;
    r.dimension = DimensionOf(b.Dimension);
    switch (b.Type)
    {
    case D3D_SIT_CBUFFER:
        r.kind = ResourceKind::ConstantBuffer;
        r.cls = ResourceClass::CBuffer;
        r.dimension = Dimension::None;
        break;
    case D3D_SIT_TBUFFER:
        r.kind = ResourceKind::TextureBuffer;
        r.cls = ResourceClass::Texture;
        r.dimension = Dimension::None;
        break;
    case D3D_SIT_TEXTURE:
        r.kind = r.dimension == Dimension::Buffer ? ResourceKind::TypedBuffer : ResourceKind::Texture;
        r.cls = ResourceClass::Texture;
        r.sampledType = ReturnType(b.ReturnType);
        break;
    case D3D_SIT_SAMPLER:
        r.kind = ResourceKind::Sampler;
        r.cls = ResourceClass::Sampler;
        r.dimension = Dimension::None;
        break;
    case D3D_SIT_UAV_RWTYPED:
    case D3D_SIT_UAV_FEEDBACKTEXTURE:
        r.kind = r.dimension == Dimension::Buffer ? ResourceKind::RWTypedBuffer : ResourceKind::RWTexture;
        r.cls = ResourceClass::Uav;
        r.sampledType = ReturnType(b.ReturnType);
        break;
    case D3D_SIT_STRUCTURED:
        r.kind = ResourceKind::StructuredBuffer;
        r.cls = ResourceClass::Texture;
        r.stride = b.NumSamples;
        r.dimension = Dimension::None;
        break;
    case D3D_SIT_BYTEADDRESS:
        r.kind = ResourceKind::ByteAddressBuffer;
        r.cls = ResourceClass::Texture;
        r.dimension = Dimension::None;
        break;
    case D3D_SIT_UAV_RWSTRUCTURED:
    case D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER:
        r.kind = ResourceKind::RWStructuredBuffer;
        r.cls = ResourceClass::Uav;
        r.stride = b.NumSamples;
        r.dimension = Dimension::None;
        break;
    case D3D_SIT_UAV_RWBYTEADDRESS:
        r.kind = ResourceKind::RWByteAddressBuffer;
        r.cls = ResourceClass::Uav;
        r.dimension = Dimension::None;
        break;
    case D3D_SIT_UAV_APPEND_STRUCTURED:
        r.kind = ResourceKind::AppendBuffer;
        r.cls = ResourceClass::Uav;
        r.stride = b.NumSamples;
        r.dimension = Dimension::None;
        break;
    case D3D_SIT_UAV_CONSUME_STRUCTURED:
        r.kind = ResourceKind::ConsumeBuffer;
        r.cls = ResourceClass::Uav;
        r.stride = b.NumSamples;
        r.dimension = Dimension::None;
        break;
    case D3D_SIT_RTACCELERATIONSTRUCTURE:
        r.kind = ResourceKind::AccelerationStructure;
        r.cls = ResourceClass::Texture;
        r.dimension = Dimension::None;
        break;
    default: return false;
    }
    return true;
}

// A member (and a structure's members after it, depth first). Direct3D gives a nested member no size of its own:
// such a member's size reads kNoRegister and is not compared.
void MemberOf(ID3D12ShaderReflectionType* type, const std::string& name, uint32_t offset, uint32_t size, int32_t parent,
    std::vector<Member>& out, int depth)
{
    D3D12_SHADER_TYPE_DESC desc{};
    if (!type || FAILED(type->GetDesc(&desc)))
        return;
    Member m;
    m.name = name;
    m.offset = offset;
    m.size = size;
    m.cls = VariableClass(desc.Class);
    m.type = m.cls == TypeClass::Struct ? ScalarType::Void : VariableType(desc.Type);
    m.rows = desc.Rows;
    m.columns = desc.Columns;
    m.elements = desc.Elements;
    m.members = desc.Members;
    m.parent = parent;
    const int32_t self = int32_t(out.size());
    out.push_back(m);
    if (m.cls != TypeClass::Struct || depth >= 16)
        return;
    for (UINT k = 0; k < desc.Members; ++k)
    {
        ID3D12ShaderReflectionType* member = type->GetMemberTypeByIndex(k);
        D3D12_SHADER_TYPE_DESC memberDesc{};
        if (!member || FAILED(member->GetDesc(&memberDesc)))
            continue;
        const char* memberName = type->GetMemberTypeName(k);
        MemberOf(member, name + "." + (memberName ? memberName : ""), offset + memberDesc.Offset, kNoRegister, self, out,
            depth + 1);
    }
}

void SignatureOf(ID3D12ShaderReflection* shader, UINT count, int which, bool patch, std::vector<Signature>& out,
    std::set<std::string>* unread = nullptr)
{
    for (UINT i = 0; i < count; ++i)
    {
        D3D12_SIGNATURE_PARAMETER_DESC p{};
        const HRESULT hr = which == 0 ? shader->GetInputParameterDesc(i, &p) :
            which == 1                ? shader->GetOutputParameterDesc(i, &p) :
                                        shader->GetPatchConstantParameterDesc(i, &p);
        if (FAILED(hr) || !p.SemanticName)
            continue;
        Signature s;
        s.semantic = Upper(p.SemanticName);
        s.index = p.SemanticIndex;
        s.systemValue = SystemValueOf(p.SystemValueType);
        s.location = p.Register;
        uint32_t components = 0;
        for (uint32_t bit = 0; bit < 4; ++bit)
            components += (p.Mask >> bit) & 1;
        s.components = components;
        s.type = ComponentType(p.ComponentType);
        s.patch = patch;
        if (unread && !p.ReadWriteMask)
            unread->insert(s.semantic + (patch ? "#patch" : "") + std::to_string(s.index));
        out.push_back(std::move(s));
    }
}
} // namespace

bool LoadDxc(const std::wstring& folder, std::string& reason)
{
    if (g_create)
        return true;
    std::wstring path = folder;
    if (!path.empty() && path.back() != L'\\' && path.back() != L'/')
        path += L'\\';
    path += L"dxcompiler.dll";
    const HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module)
    {
        reason = "dxcompiler.dll is not loadable from the given folder";
        return false;
    }
    g_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(module, "DxcCreateInstance"));
    if (!g_create)
    {
        reason = "dxcompiler.dll has no DxcCreateInstance";
        return false;
    }
    // The library's compiles use the same copy.
    return gvk::shader::LoadCompiler(folder.c_str(), reason);
}

TwinReflector::TwinReflector()
{
    IDxcUtils* created = nullptr;
    if (g_create && SUCCEEDED(g_create(CLSID_DxcUtils, IID_PPV_ARGS(&created))))
        utils = created;
}

TwinReflector::~TwinReflector()
{
    if (utils)
        static_cast<IDxcUtils*>(utils)->Release();
}

bool TwinReflector::Reflect(const std::vector<uint8_t>& blob, Stage stage, Reflection& out, std::string& error)
{
    out = {};
    unread.clear();
    out.stage = stage;
    if (!utils || blob.empty())
    {
        error = "no DXC or no reflection blob";
        return false;
    }
    const DxcBuffer buffer{blob.data(), blob.size(), 0};
    ID3D12ShaderReflection* shader = nullptr;
    if (FAILED(static_cast<IDxcUtils*>(utils)->CreateReflection(&buffer, IID_PPV_ARGS(&shader))) || !shader)
    {
        error = "DXC cannot read the twin's reflection";
        return false;
    }
    D3D12_SHADER_DESC desc{};
    shader->GetDesc(&desc);
    for (UINT i = 0; i < desc.BoundResources; ++i)
    {
        D3D12_SHADER_INPUT_BIND_DESC b{};
        Resource r;
        if (SUCCEEDED(shader->GetResourceBindingDesc(i, &b)) && ResourceOf(b, r))
            out.resources.push_back(std::move(r));
    }
    for (UINT i = 0; i < desc.ConstantBuffers; ++i)
    {
        ID3D12ShaderReflectionConstantBuffer* table = shader->GetConstantBufferByIndex(i);
        D3D12_SHADER_BUFFER_DESC bufferDesc{};
        if (!table || FAILED(table->GetDesc(&bufferDesc)) ||
            (bufferDesc.Type != D3D_CT_CBUFFER && bufferDesc.Type != D3D_CT_TBUFFER))
            continue;
        ConstantBuffer cb;
        cb.name = bufferDesc.Name ? bufferDesc.Name : "";
        cb.size = bufferDesc.Size;
        D3D12_SHADER_INPUT_BIND_DESC bind{};
        if (bufferDesc.Name && SUCCEEDED(shader->GetResourceBindingDescByName(bufferDesc.Name, &bind)))
        {
            cb.reg = bind.BindPoint;
            cb.set = bind.Space;
        }
        for (UINT v = 0; v < bufferDesc.Variables; ++v)
        {
            ID3D12ShaderReflectionVariable* variable = table->GetVariableByIndex(v);
            D3D12_SHADER_VARIABLE_DESC variableDesc{};
            if (!variable || FAILED(variable->GetDesc(&variableDesc)))
                continue;
            MemberOf(variable->GetType(), variableDesc.Name ? variableDesc.Name : "", variableDesc.StartOffset,
                variableDesc.Size, -1, cb.members, 0);
        }
        out.cbuffers.push_back(std::move(cb));
    }
    SignatureOf(shader, desc.InputParameters, 0, false, out.inputs, &unread);
    SignatureOf(shader, desc.OutputParameters, 1, false, out.outputs);
    // Patch constants are the hull shader's outputs and the domain shader's inputs.
    if (stage == Stage::Hull)
        SignatureOf(shader, desc.PatchConstantParameters, 2, true, out.outputs);
    else if (stage == Stage::Domain)
        SignatureOf(shader, desc.PatchConstantParameters, 2, true, out.inputs, &unread);
    if (stage == Stage::Compute || stage == Stage::Mesh || stage == Stage::Task)
        shader->GetThreadGroupSize(&out.groupSize[0], &out.groupSize[1], &out.groupSize[2]);
    ReleaseCom(shader);
    return true;
}
} // namespace pack_convert
