// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The comparison of the SPIR-V's reflection with the DXIL twin's: every resource of space 0 by name (class,
// register, array size, kind, dimension, element type, stride), every constant buffer by name (register, size and
// each member's name, offset, size, class, type, rows, columns, elements and members), the stage's inputs and
// outputs by semantic and index, the compute group size. A difference is named by its class so that the run can
// count them.
#include "pack_convert.h"

#include <map>
#include <set>

namespace pack_convert
{
namespace
{
using namespace gvk::shader;

const char* ClassName(ResourceClass cls)
{
    switch (cls)
    {
    case ResourceClass::CBuffer: return "b";
    case ResourceClass::Texture: return "t";
    case ResourceClass::Sampler: return "s";
    case ResourceClass::Uav: return "u";
    case ResourceClass::Counter: return "counter";
    default: return "none";
    }
}

std::string Num(uint32_t value)
{
    return value == kNoRegister ? std::string("-") : std::to_string(value);
}

bool HasTypedElement(ResourceKind kind)
{
    return kind == ResourceKind::Texture || kind == ResourceKind::TypedBuffer || kind == ResourceKind::RWTexture ||
        kind == ResourceKind::RWTypedBuffer;
}

bool HasStride(ResourceKind kind)
{
    return kind == ResourceKind::StructuredBuffer || kind == ResourceKind::RWStructuredBuffer ||
        kind == ResourceKind::AppendBuffer || kind == ResourceKind::ConsumeBuffer;
}

// One element per semantic index, as a Direct3D signature lists them.
struct Element
{
    uint32_t components;
    ScalarType type;
    SystemValue value;
};

bool Folded(SystemValue value)
{
    // A built-in array in SPIR-V, one element per index in Direct3D: compared by presence.
    return value == SystemValue::TessFactor || value == SystemValue::InsideTessFactor ||
        value == SystemValue::ClipDistance || value == SystemValue::CullDistance;
}

bool NoSignatureElement(SystemValue value)
{
    // What Direct3D keeps out of signatures: compute, thread and tessellation control indices, draw parameters.
    return uint32_t(value) >= uint32_t(SystemValue::DispatchThreadId);
}

ScalarType Family(ScalarType type)
{
    switch (type)
    {
    case ScalarType::Half:
    case ScalarType::Double: return ScalarType::Float;
    case ScalarType::Int16:
    case ScalarType::Int64: return ScalarType::Int;
    case ScalarType::UInt16:
    case ScalarType::UInt64: return ScalarType::UInt;
    default: return type;
    }
}

std::map<std::pair<std::string, uint32_t>, Element> Elements(const std::vector<Signature>& list, bool spirv)
{
    std::map<std::pair<std::string, uint32_t>, Element> out;
    for (const Signature& s : list)
    {
        if (NoSignatureElement(s.systemValue) || (spirv && s.systemValue == SystemValue::Other))
            continue;
        if (Folded(s.systemValue))
        {
            out[{s.semantic + (s.patch ? "#patch" : ""), 0}] = {0, ScalarType::Float, s.systemValue};
            continue;
        }
        const uint32_t locations = spirv ? s.locations : 1;
        for (uint32_t i = 0; i < locations; ++i)
            out[{s.semantic + (s.patch ? "#patch" : ""), s.index + i}] = {s.components, Family(s.type), s.systemValue};
    }
    return out;
}

void CompareSignatures(const char* side, const std::vector<Signature>& spirvList, const std::vector<Signature>& dxilList,
    std::vector<Difference>& out, const std::set<std::string>* unread)
{
    const auto spirv = Elements(spirvList, true);
    const auto dxil = Elements(dxilList, false);
    const std::string prefix = side;
    for (const auto& [key, e] : dxil)
    {
        const auto it = spirv.find(key);
        const std::string name = key.first + std::to_string(key.second);
        if (it == spirv.end())
        {
            if (unread && unread->count(name))
                out.push_back({prefix + " never read (DXIL keeps it, SPIR-V drops it)", name, true});
            // A domain shader's patch-constant table carries the hull's write mask, not a read mask: an element
            // the shader never loads keeps a full mask there and is gone from the SPIR-V.
            else if (unread && key.first.ends_with("#patch"))
                out.push_back({prefix + " patch constant the domain shader never loads", name, true});
            else
                out.push_back({prefix + " in the DXIL twin only", name});
            continue;
        }
        if (Folded(e.value))
            continue;
        if (it->second.value != e.value)
            out.push_back({prefix + " system value differs", name});
        if (it->second.components != e.components)
            out.push_back({prefix + " components differ",
                name + ": " + std::to_string(it->second.components) + " vs " + std::to_string(e.components)});
        if (it->second.type != e.type)
            out.push_back({prefix + " component type differs", name});
    }
    for (const auto& [key, e] : spirv)
    {
        if (!dxil.count(key))
            out.push_back({prefix + " in the SPIR-V only", key.first + std::to_string(key.second)});
    }
}

void CompareMembers(const ConstantBuffer& s, const ConstantBuffer& d, std::vector<Difference>& out)
{
    if (s.members.size() != d.members.size())
    {
        out.push_back({"cbuffer member count differs",
            s.name + ": " + std::to_string(s.members.size()) + " vs " + std::to_string(d.members.size())});
        return;
    }
    for (size_t i = 0; i < s.members.size(); ++i)
    {
        const Member& a = s.members[i];
        const Member& b = d.members[i];
        const std::string where = s.name + "." + b.name;
        if (a.name != b.name)
        {
            out.push_back({"cbuffer member name differs", s.name + ": " + a.name + " vs " + b.name});
            continue;
        }
        if (a.offset != b.offset)
            out.push_back({"cbuffer member offset differs", where + ": " + Num(a.offset) + " vs " + Num(b.offset)});
        if (b.size != kNoRegister && a.size != b.size)
            out.push_back({"cbuffer member size differs", where + ": " + Num(a.size) + " vs " + Num(b.size)});
        if (a.cls != b.cls)
            out.push_back({"cbuffer member class differs", where});
        if (a.type != b.type)
        {
            if (a.type == ScalarType::UInt && b.type == ScalarType::Bool)
                out.push_back({"cbuffer bool reads as uint", where, true});
            else if (a.type == ScalarType::Float && b.type == ScalarType::Half)
                out.push_back({"cbuffer min16float reads as float", where, true});
            else
                out.push_back({"cbuffer member type differs", where});
        }
        if (a.rows != b.rows || a.columns != b.columns)
            out.push_back({"cbuffer member rows or columns differ", where + ": " + std::to_string(a.rows) + "x" +
                    std::to_string(a.columns) + " vs " + std::to_string(b.rows) + "x" + std::to_string(b.columns)});
        if (a.elements != b.elements)
            out.push_back({"cbuffer member elements differ", where});
        if (a.members != b.members)
            out.push_back({"cbuffer member members differ", where});
    }
}
} // namespace

const char* StageName(Stage stage)
{
    switch (stage)
    {
    case Stage::Vertex: return "vs";
    case Stage::Pixel: return "ps";
    case Stage::Geometry: return "gs";
    case Stage::Hull: return "hs";
    case Stage::Domain: return "ds";
    case Stage::Compute: return "cs";
    case Stage::Mesh: return "ms";
    case Stage::Task: return "as";
    default: return "?";
    }
}

const char* KindName(ResourceKind kind)
{
    switch (kind)
    {
    case ResourceKind::ConstantBuffer: return "cbuffer";
    case ResourceKind::TextureBuffer: return "tbuffer";
    case ResourceKind::Texture: return "texture";
    case ResourceKind::TypedBuffer: return "typed buffer";
    case ResourceKind::StructuredBuffer: return "structured buffer";
    case ResourceKind::ByteAddressBuffer: return "byte address buffer";
    case ResourceKind::Sampler: return "sampler";
    case ResourceKind::RWTexture: return "rw texture";
    case ResourceKind::RWTypedBuffer: return "rw typed buffer";
    case ResourceKind::RWStructuredBuffer: return "rw structured buffer";
    case ResourceKind::RWByteAddressBuffer: return "rw byte address buffer";
    case ResourceKind::AppendBuffer: return "append buffer";
    case ResourceKind::ConsumeBuffer: return "consume buffer";
    case ResourceKind::Counter: return "counter";
    case ResourceKind::AccelerationStructure: return "acceleration structure";
    default: return "?";
    }
}

void Compare(const Reflection& spirv, const Reflection& dxil, std::vector<Difference>& out, const std::set<std::string>* unread)
{
    // ---- resources ----
    std::map<std::string, const Resource*> spirvByName, spirvSpaced;
    std::set<std::string> counters;
    for (const Resource& r : spirv.resources)
    {
        if (r.aliasOf >= 0)
            continue;
        if (r.cls == ResourceClass::Counter)
        {
            counters.insert(r.name);
            continue;
        }
        (r.set ? spirvSpaced : spirvByName)[r.name] = &r;
    }
    std::set<std::string> dxilNames;
    for (const Resource& d : dxil.resources)
    {
        // The register shifts apply to space 0 alone: elsewhere the set is the space and the binding the register.
        if (d.set != 0)
        {
            // The sources that branch on GRIZZLY_SPIRV (rt_common.hlsli) put a bindless array of D3D space 100 + n
            // at set 7, binding n, and read the D3D path's tables of the other spaces by device address.
            const auto spaced = spirvSpaced.find(d.name);
            const bool bindless = spaced != spirvSpaced.end() && d.set >= 100 && spaced->second->set == 7 &&
                spaced->second->binding == d.set - 100;
            if (spaced == spirvSpaced.end())
            {
                if (spirv.abilities & AbilityBufferAddress)
                    out.push_back({"resource the SPIR-V reads by device address", d.name + " (space " + Num(d.set) + ")",
                        true});
                else
                    out.push_back({"resource in the DXIL twin only", d.name + " (space " + Num(d.set) + ")"});
            }
            else if (bindless)
                out.push_back({"bindless array: space 100 + n is set 7, binding n", d.name, true});
            else if (spaced->second->set != d.set || spaced->second->binding != d.reg)
                out.push_back({"resource outside space 0 is bound elsewhere", d.name + ": set " +
                    Num(spaced->second->set) + " binding " + Num(spaced->second->binding) + " vs space " + Num(d.set) +
                    " register " + Num(d.reg)});
            spirvSpaced.erase(d.name);
            continue;
        }
        dxilNames.insert(d.name);
        const auto it = spirvByName.find(d.name);
        // A shader that reads a raw buffer only 4-wide (da_raw_buffer.h under GRIZZLY_SPIRV) has the view
        // "<name>_v4" at <name>'s register instead of the buffer.
        const auto view = spirvByName.find(d.name + "_v4");
        if (it == spirvByName.end() && view != spirvByName.end() && view->second->cls == d.cls &&
            view->second->reg == d.reg)
        {
            out.push_back({"raw buffer read only through its 4-wide view", d.name, true});
            dxilNames.insert(view->first);
            continue;
        }
        if (it == spirvByName.end())
        {
            out.push_back({"resource in the DXIL twin only", d.name + " (" + KindName(d.kind) + ")"});
            continue;
        }
        const Resource& s = *it->second;
        if (s.cls != d.cls)
            out.push_back({"resource class differs", d.name + ": " + ClassName(s.cls) + " vs " + ClassName(d.cls)});
        else if (s.reg != d.reg)
            out.push_back({"resource register differs", d.name + ": " + Num(s.reg) + " vs " + Num(d.reg)});
        if (s.count != d.count)
            out.push_back({"resource array size differs", d.name + ": " + Num(s.count) + " vs " + Num(d.count)});
        if (s.kind != d.kind)
            out.push_back({"resource kind differs", d.name + ": " + KindName(s.kind) + " vs " + KindName(d.kind)});
        else
        {
            if (HasTypedElement(d.kind) && s.dimension != d.dimension)
                out.push_back({"resource dimension differs", d.name});
            if (HasTypedElement(d.kind) && s.sampledType != d.sampledType)
                out.push_back({"resource element type differs", d.name});
            if (HasStride(d.kind) && s.stride != d.stride)
                out.push_back({"resource stride differs", d.name + ": " + Num(s.stride) + " vs " + Num(d.stride)});
        }
        // A counted UAV of the twin has its counter in the SPIR-V.
        const bool counted = d.kind == ResourceKind::AppendBuffer || d.kind == ResourceKind::ConsumeBuffer;
        if (counted && !counters.count(d.name))
            out.push_back({"counter in the DXIL twin only", d.name});
    }
    for (const auto& [name, r] : spirvByName)
    {
        if (dxilNames.count(name))
            continue;
        out.push_back({r->cls == ResourceClass::Unknown ? "resource the DXIL twin has not (bound to nothing)" :
                                                          "resource in the SPIR-V only",
            name + " (" + KindName(r->kind) + ")"});
    }
    for (const auto& [name, r] : spirvSpaced)
        out.push_back({"resource in the SPIR-V only", name + " (set " + Num(r->set) + ")"});
    for (const std::string& name : counters)
    {
        if (!dxilNames.count(name))
            out.push_back({"counter in the SPIR-V only", name});
    }

    // ---- constant buffers ----
    std::map<std::string, const ConstantBuffer*> spirvBuffers;
    for (const ConstantBuffer& cb : spirv.cbuffers)
        spirvBuffers[cb.name] = &cb;
    std::set<std::string> dxilBuffers;
    for (const ConstantBuffer& d : dxil.cbuffers)
    {
        if (d.set != 0)
            continue;
        dxilBuffers.insert(d.name);
        const auto it = spirvBuffers.find(d.name);
        if (it == spirvBuffers.end())
        {
            out.push_back({"cbuffer in the DXIL twin only", d.name});
            continue;
        }
        const ConstantBuffer& s = *it->second;
        if (s.reg != d.reg)
            out.push_back({"cbuffer register differs", d.name + ": " + Num(s.reg) + " vs " + Num(d.reg)});
        if (s.size != d.size)
            out.push_back({"cbuffer size differs", d.name + ": " + Num(s.size) + " vs " + Num(d.size)});
        CompareMembers(s, d, out);
    }
    for (const auto& [name, cb] : spirvBuffers)
    {
        if (!dxilBuffers.count(name))
            out.push_back({"cbuffer in the SPIR-V only", name});
    }

    // ---- stage interface ----
    if (spirv.stage != Stage::Compute)
    {
        CompareSignatures("input", spirv.inputs, dxil.inputs, out, unread);
        CompareSignatures("output", spirv.outputs, dxil.outputs, out, nullptr);
    }
    if (spirv.groupSize[0] != dxil.groupSize[0] || spirv.groupSize[1] != dxil.groupSize[1] ||
        spirv.groupSize[2] != dxil.groupSize[2])
        out.push_back({"group size differs", std::to_string(spirv.groupSize[0]) + "," + std::to_string(spirv.groupSize[1]) +
                "," + std::to_string(spirv.groupSize[2]) + " vs " + std::to_string(dxil.groupSize[0]) + "," +
                std::to_string(dxil.groupSize[1]) + "," + std::to_string(dxil.groupSize[2])});
}

bool SameReflection(const Reflection& a, const Reflection& b)
{
    auto sameResource = [](const Resource& x, const Resource& y) {
        return x.name == y.name && x.cls == y.cls && x.kind == y.kind && x.dimension == y.dimension &&
            x.descriptor == y.descriptor && x.sampledType == y.sampledType && x.set == y.set && x.binding == y.binding &&
            x.reg == y.reg && x.count == y.count && x.stride == y.stride && x.aliasOf == y.aliasOf &&
            x.bindingWord == y.bindingWord && x.setWord == y.setWord;
    };
    auto sameMember = [](const Member& x, const Member& y) {
        return x.name == y.name && x.offset == y.offset && x.size == y.size && x.cls == y.cls && x.type == y.type &&
            x.rows == y.rows && x.columns == y.columns && x.elements == y.elements && x.members == y.members &&
            x.parent == y.parent;
    };
    auto sameSignature = [](const Signature& x, const Signature& y) {
        return x.semantic == y.semantic && x.index == y.index && x.systemValue == y.systemValue &&
            x.location == y.location && x.locations == y.locations && x.components == y.components &&
            x.type == y.type && x.builtIn == y.builtIn && x.locationWord == y.locationWord && x.patch == y.patch &&
            x.perPrimitive == y.perPrimitive;
    };
    if (a.stage != b.stage || a.entry != b.entry || a.pushConstantBytes != b.pushConstantBytes ||
        a.abilities != b.abilities || a.capabilities != b.capabilities || a.extensions != b.extensions ||
        a.sampleShading != b.sampleShading || a.depthReplacing != b.depthReplacing ||
        a.groupSize[0] != b.groupSize[0] || a.groupSize[1] != b.groupSize[1] || a.groupSize[2] != b.groupSize[2] ||
        a.resources.size() != b.resources.size() || a.cbuffers.size() != b.cbuffers.size() ||
        a.inputs.size() != b.inputs.size() || a.outputs.size() != b.outputs.size())
        return false;
    for (size_t i = 0; i < a.resources.size(); ++i)
    {
        if (!sameResource(a.resources[i], b.resources[i]))
            return false;
    }
    for (size_t i = 0; i < a.cbuffers.size(); ++i)
    {
        const ConstantBuffer& x = a.cbuffers[i];
        const ConstantBuffer& y = b.cbuffers[i];
        if (x.name != y.name || x.reg != y.reg || x.set != y.set || x.binding != y.binding || x.size != y.size ||
            x.resource != y.resource || x.members.size() != y.members.size())
            return false;
        for (size_t k = 0; k < x.members.size(); ++k)
        {
            if (!sameMember(x.members[k], y.members[k]))
                return false;
        }
    }
    for (size_t i = 0; i < a.inputs.size(); ++i)
    {
        if (!sameSignature(a.inputs[i], b.inputs[i]))
            return false;
    }
    for (size_t i = 0; i < a.outputs.size(); ++i)
    {
        if (!sameSignature(a.outputs[i], b.outputs[i]))
            return false;
    }
    return true;
}
} // namespace pack_convert
