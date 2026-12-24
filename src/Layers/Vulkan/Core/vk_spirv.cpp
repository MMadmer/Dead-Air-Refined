// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The shaders of xrVulkan: a module's interface from the reflection its container v2 carries
// (docs/dead-air/vulkan-native/SHADERS.md), the stage linking and the device check.
//
// Bindings. Every resource of space 0 is compiled at class base plus its Direct3D register (Shader/, spirv::
// AssignRegisters), so the engine's Direct3D 11 slots mean the same in the module; the layer only moves set 0 to
// the stage's set, and the blocks all the stages of a draw share (constant_sets.h) to a set of theirs. Stage I/O. DXC
// gives locations in declaration order per stage; a vertex shader and the pixel shader it feeds may declare their
// structs differently. Inputs are matched by semantic at pipeline creation (RelinkInputs), like Direct3D 11 matches
// signatures.
#include "vk_layer.h"

#include <algorithm>

namespace gvk::impl
{
namespace
{
namespace gs = gvk::shader;

u8 ClassOf(gs::ResourceClass cls)
{
    switch (cls)
    {
    case gs::ResourceClass::CBuffer: return kClassCB;
    case gs::ResourceClass::Texture: return kClassSRV;
    case gs::ResourceClass::Sampler: return kClassSampler;
    case gs::ResourceClass::Uav: return kClassUAV;
    case gs::ResourceClass::Counter: return kClassCounter;
    default: return kClassUnknown;
    }
}

u32 BaseOf(u8 cls)
{
    switch (cls)
    {
    case kClassCB: return kBindingCB;
    case kClassSRV: return kBindingSRV;
    case kClassSampler: return kBindingSampler;
    case kClassUAV: return kBindingUAV;
    case kClassCounter: return kBindingCounter;
    default: return kBindingLimit;
    }
}

u32 SlotLimit(u8 cls)
{
    switch (cls)
    {
    case kClassCB: return kMaxCBs;
    case kClassSRV: return kMaxSRVs;
    case kClassSampler: return kMaxSamplers;
    case kClassUAV:
    case kClassCounter: return kMaxUAVs;
    default: return 0;
    }
}

u8 ViewTypeOf(gs::Dimension dimension)
{
    switch (dimension)
    {
    case gs::Dimension::Texture1D: return u8(VK_IMAGE_VIEW_TYPE_1D);
    case gs::Dimension::Texture1DArray: return u8(VK_IMAGE_VIEW_TYPE_1D_ARRAY);
    case gs::Dimension::Texture2D:
    case gs::Dimension::Texture2DMS: return u8(VK_IMAGE_VIEW_TYPE_2D);
    case gs::Dimension::Texture2DArray:
    case gs::Dimension::Texture2DMSArray: return u8(VK_IMAGE_VIEW_TYPE_2D_ARRAY);
    case gs::Dimension::Texture3D: return u8(VK_IMAGE_VIEW_TYPE_3D);
    case gs::Dimension::TextureCube: return u8(VK_IMAGE_VIEW_TYPE_CUBE);
    case gs::Dimension::TextureCubeArray: return u8(VK_IMAGE_VIEW_TYPE_CUBE_ARRAY);
    default: return 0xFF;
    }
}

// The container's stage in the Direct3D 11 slot it is created through.
bool StageFits(gs::Stage module, Stage slot)
{
    switch (slot)
    {
    case Stage::VS: return module == gs::Stage::Vertex;
    case Stage::PS: return module == gs::Stage::Pixel;
    case Stage::GS: return module == gs::Stage::Geometry;
    case Stage::HS: return module == gs::Stage::Hull;
    case Stage::DS: return module == gs::Stage::Domain;
    case Stage::CS: return module == gs::Stage::Compute;
    default: return false;
    }
}

bool IntegerType(gs::ScalarType type)
{
    switch (type)
    {
    case gs::ScalarType::Int:
    case gs::ScalarType::UInt:
    case gs::ScalarType::Int16:
    case gs::ScalarType::UInt16:
    case gs::ScalarType::Int64:
    case gs::ScalarType::UInt64: return true;
    default: return false;
    }
}

void AddVars(const std::vector<gs::Signature>& from, std::vector<ShaderInterface::Var>& to)
{
    for (const gs::Signature& s : from)
    {
        // Built-ins have no location: nothing links them by semantic.
        if (s.location == ~0u || !s.locationWord)
            continue;
        ShaderInterface::Var var;
        var.semantic = s.semantic;
        var.index = s.index;
        var.location = s.location;
        var.locations = s.locations;
        var.components = s.components;
        var.integer = IntegerType(s.type);
        var.patch = s.patch;
        var.locationWord = s.locationWord;
        to.push_back(std::move(var));
    }
}

// What two shaders have to agree on to read one range of a block: its members by name, place and type. Never 0 for a
// buffer of the module.
u64 LayoutOf(const gs::Reflection& r, size_t resource)
{
    for (const gs::ConstantBuffer& buffer : r.cbuffers)
    {
        if (buffer.resource != resource)
            continue;
        u64 hash = buffer.size;
        for (const gs::Member& m : buffer.members)
        {
            const u32 place[] = {m.offset, m.size, u32(m.cls), u32(m.type), m.rows, m.columns, m.elements, m.members};
            hash = Hash64(m.name.data(), m.name.size(), Hash64(place, sizeof(place), hash));
        }
        return hash | 1;
    }
    return 0;
}
} // namespace

bool PrepareShader(const gvk::shader::ContainerView& view, Stage stage, const DynamicShares& shares, SharedLayouts& shared,
    std::vector<u32>& out, ShaderInterface& iface, std::string& entry, std::string& error)
{
    const gs::Reflection& r = view.reflection;
    iface = {};
    if (!StageFits(view.stage, stage))
    {
        error = "the module's entry point is for another stage";
        return false;
    }
    entry = r.entry;
    out.assign(view.spirv, view.spirv + view.spirvWords);

    AddVars(r.inputs, iface.inputs);
    AddVars(r.outputs, iface.outputs);
    iface.sampleShading = r.sampleShading;
    for (u32 c = 0; c < 3; ++c)
    {
        if (r.groupSize[c])
            iface.localSize[c] = r.groupSize[c];
    }
    // The RT lane's push constants (the tables' addresses): one block in compute shaders.
    if (r.pushConstantBytes)
    {
        if (stage != Stage::CS)
        {
            error = "push constants outside compute shaders";
            return false;
        }
        iface.pushConstants = kRtPushConstantBytes;
    }

    const u32 set = SetOf(stage);
    u32 items = 0;
    auto patch = [&](u32 word, u32 value) {
        if (word && word < out.size())
            out[word] = value;
    };
    for (size_t i = 0; i < r.resources.size(); ++i)
    {
        const gs::Resource& res = r.resources[i];
        // The bindless arrays: the device's set, at the bindings they declare.
        if (res.set == kBindlessSet)
        {
            if (stage != Stage::CS && stage != Stage::PS)
            {
                error = "bindless arrays outside compute and pixel shaders";
                return false;
            }
            patch(res.setWord, stage == Stage::CS ? kComputeBindlessSet : kGraphicsBindlessSet);
            iface.bindless = true;
            continue;
        }
        if (res.set != 0)
        {
            error = "a resource in descriptor set " + std::to_string(res.set) + " (" + res.name + ")";
            return false;
        }
        if (stage != Stage::CS && res.cls == gs::ResourceClass::CBuffer && res.count == 1 && res.reg < kMaxCBs)
        {
            const u32 block = SharedBlock(res.name);
            const u64 layout = block < kSharedBlockCount ? LayoutOf(r, i) : 0;
            if (layout && shared.Take(block, layout))
            {
                patch(res.setWord, kSharedSet);
                patch(res.bindingWord, block);
                iface.sharedBlocks |= u8(1u << block);
                iface.sharedSlots[block] = u8(res.reg);
                iface.sharedMask |= u16(1u << res.reg);
                continue;
            }
        }
        patch(res.setWord, set);
        // Another view of a buffer at the same binding (da_raw_buffer.h) is one descriptor with it.
        if (res.aliasOf >= 0)
            continue;
        if (!res.count)
        {
            error = "unbounded resource arrays are not supported on the Direct3D 11 path";
            return false;
        }
        if (res.binding > 255 || res.count > kMaxSetItems - items)
        {
            error = "a resource binding past the layer's range (" + res.name + ")";
            return false;
        }
        items += res.count;

        SetBinding b;
        b.binding = u8(res.binding);
        b.type = res.descriptor == gs::Descriptor::UniformBuffer ? u8(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC) :
                                                                   u8(res.descriptor);
        b.viewType = res.descriptor == gs::Descriptor::SampledImage || res.descriptor == gs::Descriptor::StorageImage ?
            ViewTypeOf(res.dimension) :
            u8(0xFF);
        b.count = u8(res.count);
        u8 cls = ClassOf(res.cls);
        // A resource without a class (a converted module's resource past every register class) keeps its binding
        // from 96 up and reads as null.
        if (cls != kClassUnknown && (res.reg + res.count > SlotLimit(cls) || res.binding != BaseOf(cls) + res.reg))
        {
            static constexpr char kFormat[] = "~ a shader resource has a register past the layer's limit (%s): it reads "
                                              "as null";
            LogOnce(&kFormat, kFormat, res.name.c_str());
            cls = kClassUnknown;
        }
        b.cls = cls;
        b.slot = cls == kClassUnknown ? 0 : u8(res.reg);
        iface.bindings.push_back(b);
        for (u32 e = 0; e < res.count && cls != kClassUnknown; ++e)
        {
            switch (cls)
            {
            case kClassCB: iface.cbMask |= u16(1u << (res.reg + e)); break;
            case kClassSRV: iface.srvMask |= 1u << (res.reg + e); break;
            case kClassSampler: iface.samplerMask |= u16(1u << (res.reg + e)); break;
            case kClassUAV: iface.uavMask |= u8(1u << (res.reg + e)); break;
            default: break;
            }
        }
    }
    std::sort(iface.bindings.begin(), iface.bindings.end(),
        [](const SetBinding& a, const SetBinding& b) { return a.binding < b.binding; });
    for (size_t i = 1; i < iface.bindings.size(); ++i)
    {
        if (iface.bindings[i].binding == iface.bindings[i - 1].binding)
        {
            error = "two resources share a binding";
            return false;
        }
    }
    // The buffers past the stage's share keep their offsets in the descriptors.
    u32 share = shares[size_t(stage)];
    for (SetBinding& b : iface.bindings)
    {
        if (b.type != u8(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC))
            continue;
        if (b.count > share)
        {
            b.type = u8(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
            continue;
        }
        share -= b.count;
        if (b.cls == kClassCB)
            iface.dynamicMask |= u16(((1u << b.count) - 1) << b.slot);
    }
    return true;
}

bool RelinkInputs(const Shader& producer, const Shader& consumer, std::vector<u32>& out)
{
    const auto& outputs = producer.iface.outputs;
    const auto& inputs = consumer.iface.inputs;
    bool differs = false;
    u32 nextFree = 0;
    for (const ShaderInterface::Var& o : outputs)
        nextFree = (std::max)(nextFree, o.location + o.locations);
    std::vector<std::pair<u32, u32>> moves; // (word, location)
    moves.reserve(inputs.size());
    for (const ShaderInterface::Var& in : inputs)
    {
        const ShaderInterface::Var* match = nullptr;
        for (const ShaderInterface::Var& o : outputs)
        {
            if (o.patch == in.patch && o.index == in.index && o.semantic == in.semantic)
            {
                match = &o;
                break;
            }
        }
        u32 location;
        if (match)
            location = match->location;
        else
        {
            // Direct3D 11 reads an unwritten input as undefined: give it a location nothing writes.
            location = nextFree;
            nextFree += in.locations;
        }
        if (location != in.location)
            differs = true;
        moves.push_back({in.locationWord, location});
    }
    if (!differs)
        return false;
    out = consumer.spirv;
    for (const auto& [word, location] : moves)
    {
        if (word < out.size())
            out[word] = location;
    }
    return true;
}

std::string MissingAbilities(Device* device, u64 abilities)
{
    const Device::ShaderFeatures& f = device->shaderFeatures;
    std::string missing;
    auto need = [&](u64 ability, bool have, const char* name) {
        if (!(abilities & ability) || have)
            return;
        if (!missing.empty())
            missing += ", ";
        missing += name;
    };
    // The abilities the device check has no feature for (subgroup operations, descriptor indexing, buffer
    // addresses, a capability the list does not name) are accepted, as the device creation enables them where the
    // renderer uses them.
    need(gs::AbilityGeometry, f.geometry, "Geometry");
    need(gs::AbilityTessellation, f.tessellation, "Tessellation");
    need(gs::AbilityFloat16, f.float16, "Float16");
    need(gs::AbilityFloat64, f.float64, "Float64");
    need(gs::AbilityInt64, f.int64, "Int64");
    need(gs::AbilityInt64Atomics, f.int64Atomics, "Int64Atomics");
    need(gs::AbilityInt16, f.int16, "Int16");
    need(gs::AbilityInt8, f.int8, "Int8");
    need(gs::AbilityClipDistance, f.clipDistance, "ClipDistance");
    need(gs::AbilityCullDistance, f.cullDistance, "CullDistance");
    need(gs::AbilityCubeArray, f.cubeArray, "ImageCubeArray");
    need(gs::AbilitySampleRate, f.sampleRate, "SampleRateShading");
    need(gs::AbilityMinLod, f.minLod, "MinLod");
    need(gs::AbilityStorageExtendedFormats, f.storageExtended, "StorageImageExtendedFormats");
    need(gs::AbilityGeometryStreams, f.geometryStreams, "GeometryStreams");
    need(gs::AbilityReadWithoutFormat, f.readWithoutFormat, "StorageImageReadWithoutFormat");
    need(gs::AbilityWriteWithoutFormat, f.writeWithoutFormat, "StorageImageWriteWithoutFormat");
    need(gs::AbilityMultiViewport, f.multiViewport, "MultiViewport");
    need(gs::AbilityShaderLayer, f.outputLayer, "ShaderLayer");
    need(gs::AbilityShaderViewportIndex, f.outputViewport, "ShaderViewportIndex");
    need(gs::AbilityDrawParameters, f.drawParameters, "DrawParameters");
    need(gs::AbilityRayQuery, f.rayQuery, "RayQuery");
    need(gs::AbilityStencilExport, f.stencilExport, "StencilExport");
    need(gs::AbilityViewportIndexLayer, f.viewportLayer, "ShaderViewportIndexLayer");
    need(gs::AbilityFullyCovered, f.fullyCovered, "FragmentFullyCovered");
    need(gs::AbilityInterlock, f.interlock, "FragmentShaderInterlock");
    return missing;
}
} // namespace gvk::impl
