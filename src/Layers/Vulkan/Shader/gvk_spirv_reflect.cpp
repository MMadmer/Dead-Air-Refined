// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The reflection of a SPIR-V module as DXC writes it for the renderer: resources by binding, constant buffers with
// their members in the Direct3D layout (-fvk-use-dx-layout), stage inputs and outputs by semantic, the compute group
// size and the abilities the module asks for. DXC's names carry what SPIR-V has no word for: "in.var.<semantic>" and
// "out.var.<semantic>" for stage variables, "type.<HLSL type>.<element>" for buffers, "counter.var.<UAV>" for counters.
#include "gvk_spirv_reflect.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace gvk::shader
{
uint32_t spirv::ShiftOf(ResourceClass cls)
{
    switch (cls)
    {
    case ResourceClass::CBuffer: return kShiftCBuffer;
    case ResourceClass::Texture: return kShiftTexture;
    case ResourceClass::Sampler: return kShiftSampler;
    case ResourceClass::Uav: return kShiftUav;
    default: return 0;
    }
}

uint32_t BindingBase(ResourceClass cls)
{
    switch (cls)
    {
    case ResourceClass::CBuffer: return kBindingCBuffer;
    case ResourceClass::Texture: return kBindingTexture;
    case ResourceClass::Sampler: return kBindingSampler;
    case ResourceClass::Uav: return kBindingUav;
    case ResourceClass::Counter: return kBindingCounter;
    default: return kBindingLimit;
    }
}

uint32_t RegisterLimit(ResourceClass cls)
{
    switch (cls)
    {
    case ResourceClass::CBuffer: return kBindingTexture - kBindingCBuffer;
    case ResourceClass::Texture: return kBindingSampler - kBindingTexture;
    case ResourceClass::Sampler: return kBindingUav - kBindingSampler;
    case ResourceClass::Uav: return kBindingCounter - kBindingUav;
    case ResourceClass::Counter: return kBindingCounter - kBindingUav;
    default: return 0;
    }
}

namespace spirv
{
std::string LiteralString(const uint32_t* words, size_t word, size_t end)
{
    if (word >= end)
        return {};
    const char* text = reinterpret_cast<const char*>(words + word);
    const size_t bytes = (end - word) * 4;
    const void* terminator = std::memchr(text, 0, bytes);
    return terminator ? std::string(text, static_cast<const char*>(terminator) - text) : std::string();
}

Stage StageOf(uint32_t model)
{
    switch (model)
    {
    case EmVertex: return Stage::Vertex;
    case EmFragment: return Stage::Pixel;
    case EmGeometry: return Stage::Geometry;
    case EmTessControl: return Stage::Hull;
    case EmTessEval: return Stage::Domain;
    case EmGLCompute: return Stage::Compute;
    case EmMesh:
    case EmMeshEXT: return Stage::Mesh;
    case EmTask:
    case EmTaskEXT: return Stage::Task;
    default: return Stage::Unknown;
    }
}
} // namespace spirv

namespace
{
using namespace spirv;

constexpr uint32_t kNone = ~0u;

struct Decorations
{
    uint32_t set = kNone, binding = kNone, location = kNone, builtIn = kNone, arrayStride = 0;
    uint32_t setWord = 0, bindingWord = 0, locationWord = 0;
    bool block = false, bufferBlock = false, patch = false, sample = false, perPrimitive = false;
};

struct MemberDecorations
{
    uint32_t offset = kNone;
    uint32_t matrixStride = 0;
    bool rowMajor = false, colMajor = false, nonWritable = false;
};

struct Type
{
    uint32_t op = 0;
    size_t word = 0;
    uint32_t length = 0;
};

struct Variable
{
    uint32_t id, type, storage;
};

std::string Upper(std::string text)
{
    for (char& c : text)
        c = char(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

// "TEXCOORD12" -> ("TEXCOORD", 12); a semantic without digits has index 0.
void SplitSemantic(const std::string& full, std::string& name, uint32_t& index)
{
    size_t end = full.size();
    while (end > 0 && std::isdigit(static_cast<unsigned char>(full[end - 1])))
        --end;
    name = Upper(full.substr(0, end));
    index = end < full.size() ? uint32_t(std::strtoul(full.c_str() + end, nullptr, 10)) : 0;
}

bool StartsWith(const std::string& text, const char* prefix)
{
    return text.rfind(prefix, 0) == 0;
}

struct BuiltInInfo
{
    uint32_t builtIn;
    SystemValue value;
    const char* semantic;
};

constexpr BuiltInInfo kBuiltIns[] = {
    {0, SystemValue::Position, "SV_POSITION"},
    {3, SystemValue::ClipDistance, "SV_CLIPDISTANCE"},
    {4, SystemValue::CullDistance, "SV_CULLDISTANCE"},
    {7, SystemValue::PrimitiveId, "SV_PRIMITIVEID"},
    {9, SystemValue::RenderTargetArrayIndex, "SV_RENDERTARGETARRAYINDEX"},
    {10, SystemValue::ViewportArrayIndex, "SV_VIEWPORTARRAYINDEX"},
    {11, SystemValue::TessFactor, "SV_TESSFACTOR"},
    {12, SystemValue::InsideTessFactor, "SV_INSIDETESSFACTOR"},
    {13, SystemValue::DomainLocation, "SV_DOMAINLOCATION"},
    {15, SystemValue::Position, "SV_POSITION"},
    {17, SystemValue::IsFrontFace, "SV_ISFRONTFACE"},
    {18, SystemValue::SampleIndex, "SV_SAMPLEINDEX"},
    {20, SystemValue::Coverage, "SV_COVERAGE"},
    {22, SystemValue::Depth, "SV_DEPTH"},
    {26, SystemValue::GroupId, "SV_GROUPID"},
    {27, SystemValue::GroupThreadId, "SV_GROUPTHREADID"},
    {28, SystemValue::DispatchThreadId, "SV_DISPATCHTHREADID"},
    {29, SystemValue::GroupIndex, "SV_GROUPINDEX"},
    {42, SystemValue::VertexId, "SV_VERTEXID"},
    {43, SystemValue::InstanceId, "SV_INSTANCEID"},
    {4424, SystemValue::DrawParameter, "BASEVERTEX"},
    {4425, SystemValue::DrawParameter, "BASEINSTANCE"},
    {4426, SystemValue::DrawParameter, "DRAWINDEX"},
    {4432, SystemValue::ShadingRate, "SV_SHADINGRATE"},
    {4440, SystemValue::ViewId, "SV_VIEWID"},
    {4444, SystemValue::ShadingRate, "SV_SHADINGRATE"},
    {5014, SystemValue::StencilRef, "SV_STENCILREF"},
    {5264, SystemValue::InnerCoverage, "SV_INNERCOVERAGE"},
    {5286, SystemValue::Barycentrics, "SV_BARYCENTRICS"},
    {5287, SystemValue::Barycentrics, "SV_BARYCENTRICS"},
    {5299, SystemValue::CullPrimitive, "SV_CULLPRIMITIVE"},
};

struct CapabilityInfo
{
    uint32_t capability;
    uint64_t ability;
};

// Capabilities every Vulkan 1.3 device has carry no bit.
constexpr uint32_t kBaseCapabilities[] = {0, 1, 43, 44, 46, 47, 50, 5345};
constexpr CapabilityInfo kCapabilities[] = {
    {2, AbilityGeometry},
    {3, AbilityTessellation},
    {9, AbilityFloat16},
    {10, AbilityFloat64},
    {11, AbilityInt64},
    {12, AbilityInt64Atomics},
    {22, AbilityInt16},
    {25, AbilityImageGatherExtended},
    {32, AbilityClipDistance},
    {33, AbilityCullDistance},
    {34, AbilityCubeArray},
    {35, AbilitySampleRate},
    {39, AbilityInt8},
    {42, AbilityMinLod},
    {45, AbilityCubeArray},
    {49, AbilityStorageExtendedFormats},
    {51, AbilityDerivativeControl},
    {54, AbilityGeometryStreams},
    {55, AbilityReadWithoutFormat},
    {56, AbilityWriteWithoutFormat},
    {57, AbilityMultiViewport},
    {61, AbilityGroupNonUniform},
    {62, AbilityGroupNonUniform},
    {63, AbilityGroupNonUniform},
    {64, AbilityGroupNonUniform},
    {65, AbilityGroupNonUniform},
    {66, AbilityGroupNonUniform},
    {67, AbilityGroupNonUniform},
    {68, AbilityGroupNonUniform},
    {69, AbilityShaderLayer},
    {70, AbilityShaderViewportIndex},
    {4427, AbilityDrawParameters},
    {4472, AbilityRayQuery},
    {5013, AbilityStencilExport},
    {5254, AbilityViewportIndexLayer},
    {5265, AbilityFullyCovered},
    {5266, AbilityMeshShading},
    {5283, AbilityMeshShading},
    {5301, AbilityNonUniformIndexing},
    {5302, AbilityRuntimeDescriptorArray},
    {5303, AbilityNonUniformIndexing},
    {5304, AbilityNonUniformIndexing},
    {5305, AbilityNonUniformIndexing},
    {5306, AbilityNonUniformIndexing},
    {5307, AbilityNonUniformIndexing},
    {5308, AbilityNonUniformIndexing},
    {5309, AbilityNonUniformIndexing},
    {5310, AbilityNonUniformIndexing},
    {5311, AbilityNonUniformIndexing},
    {5347, AbilityBufferAddress},
    {5363, AbilityInterlock},
    {5372, AbilityInterlock},
    {5378, AbilityInterlock},
    {5379, AbilityDemoteToHelper},
};

class Reader
{
public:
    // A raw reader keeps every binding as the module states it and gives no resource a register (AssignRegisters).
    Reader(const uint32_t* words, size_t count, bool raw = false) : w(words), n(count), raw(raw) {}

    bool Run(Reflection& out, std::string& error)
    {
        out = {};
        if (!w || n < kHeaderWords || w[0] != kMagic)
        {
            error = "not SPIR-V";
            return false;
        }
        if (!Collect(out))
        {
            error = "malformed SPIR-V";
            return false;
        }
        if (entryModel == kNone)
        {
            error = "the module has no entry point";
            return false;
        }
        out.stage = StageOf(entryModel);
        if (out.stage == Stage::Unknown)
        {
            error = "the entry point is of a stage the renderer has no slot for";
            return false;
        }
        out.groupSize[0] = localSize[0];
        out.groupSize[1] = localSize[1];
        out.groupSize[2] = localSize[2];
        for (const Variable& v : variables)
        {
            if (!VariableOf(v, out, error))
                return false;
        }
        return Finish(out, error);
    }

private:
    const uint32_t* w;
    size_t n;
    bool raw;
    std::unordered_map<uint32_t, std::string> names;
    std::unordered_map<uint32_t, std::vector<std::string>> memberNames;
    std::unordered_map<uint32_t, Decorations> decorations;
    std::unordered_map<uint32_t, std::vector<MemberDecorations>> memberDecorations;
    std::unordered_map<uint32_t, Type> types;
    std::unordered_map<uint32_t, uint32_t> constants;
    std::vector<Variable> variables;
    uint32_t entryModel = kNone;
    uint32_t entryId = 0;
    uint32_t localSize[3]{};
    uint32_t localSizeIds[3]{};
    bool hasLocalSizeIds = false;

    MemberDecorations& MemberDecoration(uint32_t id, uint32_t member)
    {
        std::vector<MemberDecorations>& list = memberDecorations[id];
        if (list.size() <= member)
            list.resize(size_t(member) + 1);
        return list[member];
    }

    bool Collect(Reflection& out)
    {
        return Walk(w, n, [&](const Instruction& in) {
            const size_t i = in.word;
            const size_t end = i + in.length;
            switch (in.op)
            {
            case OpName:
                if (in.length >= 3)
                    names[w[i + 1]] = LiteralString(w, i + 2, end);
                break;
            case OpMemberName:
                if (in.length >= 4)
                {
                    std::vector<std::string>& list = memberNames[w[i + 1]];
                    const uint32_t member = w[i + 2];
                    if (member < 0x10000)
                    {
                        if (list.size() <= member)
                            list.resize(size_t(member) + 1);
                        list[member] = LiteralString(w, i + 3, end);
                    }
                }
                break;
            case OpCapability:
                if (in.length >= 2)
                {
                    const uint32_t capability = w[i + 1];
                    out.capabilities.push_back(capability);
                    out.abilities |= AbilityOf(capability);
                }
                break;
            case OpExtension:
                if (in.length >= 2)
                    out.extensions.push_back(LiteralString(w, i + 1, end));
                break;
            case OpEntryPoint:
                if (entryModel == kNone && in.length >= 4)
                {
                    entryModel = w[i + 1];
                    entryId = w[i + 2];
                    out.entry = LiteralString(w, i + 3, end);
                }
                break;
            case OpExecutionMode:
                if (in.length >= 3 && w[i + 1] == entryId)
                {
                    const uint32_t mode = w[i + 2];
                    if (mode == ModeLocalSize && in.length >= 6)
                    {
                        localSize[0] = w[i + 3];
                        localSize[1] = w[i + 4];
                        localSize[2] = w[i + 5];
                    }
                    else if (mode == ModeDepthReplacing)
                        out.depthReplacing = true;
                    else if (mode == ModeDepthGreater)
                        depthMode = SystemValue::DepthGreaterEqual;
                    else if (mode == ModeDepthLess)
                        depthMode = SystemValue::DepthLessEqual;
                }
                break;
            case OpExecutionModeId:
                if (in.length >= 6 && w[i + 1] == entryId && w[i + 2] == ModeLocalSizeId)
                {
                    hasLocalSizeIds = true;
                    localSizeIds[0] = w[i + 3];
                    localSizeIds[1] = w[i + 4];
                    localSizeIds[2] = w[i + 5];
                }
                break;
            case OpDecorate:
                if (in.length >= 3)
                {
                    Decorations& d = decorations[w[i + 1]];
                    const uint32_t dec = w[i + 2];
                    const bool literal = in.length >= 4;
                    switch (dec)
                    {
                    case DecDescriptorSet:
                        if (literal)
                        {
                            d.set = w[i + 3];
                            d.setWord = uint32_t(i + 3);
                        }
                        break;
                    case DecBinding:
                        if (literal)
                        {
                            d.binding = w[i + 3];
                            d.bindingWord = uint32_t(i + 3);
                        }
                        break;
                    case DecLocation:
                        if (literal)
                        {
                            d.location = w[i + 3];
                            d.locationWord = uint32_t(i + 3);
                        }
                        break;
                    case DecBuiltIn:
                        if (literal)
                            d.builtIn = w[i + 3];
                        break;
                    case DecArrayStride:
                        if (literal)
                            d.arrayStride = w[i + 3];
                        break;
                    case DecBlock: d.block = true; break;
                    case DecBufferBlock: d.bufferBlock = true; break;
                    case DecPatch: d.patch = true; break;
                    case DecSample: d.sample = true; break;
                    case DecPerPrimitive: d.perPrimitive = true; break;
                    default: break;
                    }
                }
                break;
            case OpMemberDecorate:
                if (in.length >= 4 && w[i + 2] < 0x10000)
                {
                    MemberDecorations& d = MemberDecoration(w[i + 1], w[i + 2]);
                    switch (w[i + 3])
                    {
                    case DecOffset:
                        if (in.length >= 5)
                            d.offset = w[i + 4];
                        break;
                    case DecMatrixStride:
                        if (in.length >= 5)
                            d.matrixStride = w[i + 4];
                        break;
                    case DecRowMajor: d.rowMajor = true; break;
                    case DecColMajor: d.colMajor = true; break;
                    case DecNonWritable: d.nonWritable = true; break;
                    default: break;
                    }
                }
                break;
            case OpTypeVoid:
            case OpTypeBool:
            case OpTypeInt:
            case OpTypeFloat:
            case OpTypeVector:
            case OpTypeMatrix:
            case OpTypeImage:
            case OpTypeSampler:
            case OpTypeSampledImage:
            case OpTypeArray:
            case OpTypeRuntimeArray:
            case OpTypeStruct:
            case OpTypePointer:
            case OpTypeAccelerationStructureKHR:
                if (in.length >= 2)
                    types[w[i + 1]] = {in.op, i, in.length};
                break;
            case OpConstant:
            case OpSpecConstant:
                if (in.length >= 4)
                    constants[w[i + 2]] = w[i + 3];
                break;
            case OpVariable:
                if (in.length >= 4)
                    variables.push_back({w[i + 2], w[i + 1], w[i + 3]});
                break;
            default: break;
            }
            return true;
        }) && LocalSizeFromIds();
    }

    bool LocalSizeFromIds()
    {
        if (!hasLocalSizeIds)
            return true;
        for (uint32_t c = 0; c < 3; ++c)
        {
            const auto it = constants.find(localSizeIds[c]);
            if (it == constants.end())
                return false;
            localSize[c] = it->second;
        }
        return true;
    }

    SystemValue depthMode = SystemValue::Depth;

    const Type* TypeOf(uint32_t id) const
    {
        const auto it = types.find(id);
        return it == types.end() ? nullptr : &it->second;
    }

    // Operand `k` (1-based after the opcode word) of a type instruction, 0 when it has none.
    uint32_t Operand(const Type& t, uint32_t k) const { return k < t.length ? w[t.word + k] : 0; }

    uint32_t ConstantOf(uint32_t id) const
    {
        const auto it = constants.find(id);
        return it == constants.end() ? 0 : it->second;
    }

    const std::string& NameOf(uint32_t id) const
    {
        static const std::string empty;
        const auto it = names.find(id);
        return it == names.end() ? empty : it->second;
    }

    ScalarType ScalarOf(uint32_t id) const
    {
        const Type* t = TypeOf(id);
        if (!t)
            return ScalarType::Void;
        switch (t->op)
        {
        case OpTypeBool: return ScalarType::Bool;
        case OpTypeInt:
        {
            const uint32_t width = Operand(*t, 2);
            const bool sign = Operand(*t, 3) != 0;
            if (width == 16)
                return sign ? ScalarType::Int16 : ScalarType::UInt16;
            if (width == 64)
                return sign ? ScalarType::Int64 : ScalarType::UInt64;
            return sign ? ScalarType::Int : ScalarType::UInt;
        }
        case OpTypeFloat:
        {
            const uint32_t width = Operand(*t, 2);
            return width == 16 ? ScalarType::Half : width == 64 ? ScalarType::Double : ScalarType::Float;
        }
        case OpTypeVector:
        case OpTypeMatrix: return ScalarOf(Operand(*t, 2));
        default: return ScalarType::Void;
        }
    }

    static uint32_t ScalarBytes(ScalarType type)
    {
        switch (type)
        {
        case ScalarType::Half:
        case ScalarType::Int16:
        case ScalarType::UInt16: return 2;
        case ScalarType::Double:
        case ScalarType::Int64:
        case ScalarType::UInt64: return 8;
        default: return 4;
        }
    }

    // ---- constant buffer members ----

    // Describes a member of type `typeId` at `offset` and appends it (and a structure's members after it); returns
    // the bytes it covers.
    uint32_t Describe(uint32_t typeId, const MemberDecorations& md, const std::string& name, uint32_t offset,
        int32_t parent, std::vector<Member>& out, int depth)
    {
        Member m;
        m.name = name;
        m.offset = offset;
        m.parent = parent;
        uint32_t element = typeId;
        uint32_t elements = 0;
        uint32_t stride = 0;
        for (int guard = 0; guard < 8; ++guard)
        {
            const Type* t = TypeOf(element);
            if (!t || t->op != OpTypeArray)
                break;
            const uint32_t length = ConstantOf(Operand(*t, 3));
            const auto dec = decorations.find(element);
            // The outermost stride steps over whole elements of every inner dimension.
            if (!stride && dec != decorations.end())
                stride = dec->second.arrayStride;
            elements = elements ? elements * length : length;
            element = Operand(*t, 2);
        }
        m.elements = elements;
        const Type* t = TypeOf(element);
        uint32_t bytes = 0;
        // A structure's own entry is pushed before its members.
        const size_t self = out.size();
        if (t && t->op == OpTypeStruct)
        {
            m.cls = TypeClass::Struct;
            m.type = ScalarType::Void;
            m.members = t->length - 2;
            const size_t index = self;
            out.push_back(m);
            if (depth < 16)
            {
                const auto namesIt = memberNames.find(element);
                const auto decsIt = memberDecorations.find(element);
                uint32_t columns = 0;
                for (uint32_t k = 0; k < m.members; ++k)
                {
                    const MemberDecorations childDec =
                        decsIt != memberDecorations.end() && k < decsIt->second.size() ? decsIt->second[k] : MemberDecorations{};
                    const std::string childName = namesIt != memberNames.end() && k < namesIt->second.size() ?
                        namesIt->second[k] : std::string();
                    const uint32_t childOffset = childDec.offset == kNone ? 0 : childDec.offset;
                    const size_t childIndex = out.size();
                    const uint32_t childEnd = childOffset +
                        Describe(Operand(*t, 2 + k), childDec, name + "." + childName, offset + childOffset,
                            int32_t(index), out, depth + 1);
                    bytes = (std::max)(bytes, childEnd);
                    const Member& child = out[childIndex];
                    columns += child.rows * child.columns * (child.elements ? child.elements : 1);
                }
                out[index].columns = columns;
            }
        }
        else if (t)
        {
            m.type = ScalarOf(element);
            const uint32_t scalar = ScalarBytes(m.type);
            switch (t->op)
            {
            case OpTypeVector:
                m.cls = TypeClass::Vector;
                m.columns = Operand(*t, 3);
                bytes = m.columns * scalar;
                break;
            case OpTypeMatrix:
            {
                // DXC turns HLSL floatRxC into C-component vectors, R of them; ColMajor in SPIR-V is HLSL row_major.
                const Type* column = TypeOf(Operand(*t, 2));
                const uint32_t vectors = Operand(*t, 3);
                const uint32_t size = column ? Operand(*column, 3) : 1;
                m.rows = vectors;
                m.columns = size;
                const uint32_t register16 = md.matrixStride ? md.matrixStride : 16;
                if (md.rowMajor)
                {
                    m.cls = TypeClass::MatrixColumns;
                    bytes = (size - 1) * register16 + vectors * scalar;
                }
                else
                {
                    m.cls = TypeClass::MatrixRows;
                    bytes = (vectors - 1) * register16 + size * scalar;
                }
                break;
            }
            default:
                m.cls = TypeClass::Scalar;
                bytes = scalar;
                break;
            }
            out.push_back(m);
        }
        else
            out.push_back(m);
        const uint32_t total = elements ? (elements - 1) * stride + bytes : bytes;
        out[self].size = total;
        return total;
    }

    // ---- resources and stage variables ----

    bool VariableOf(const Variable& v, Reflection& out, std::string& error)
    {
        const Type* pointer = TypeOf(v.type);
        if (!pointer || pointer->op != OpTypePointer)
            return true;
        const uint32_t pointee = Operand(*pointer, 3);
        const auto decIt = decorations.find(v.id);
        const Decorations dec = decIt != decorations.end() ? decIt->second : Decorations{};
        switch (v.storage)
        {
        case ScInput:
        case ScOutput: return StageVariable(v, pointee, dec, out);
        case ScPushConstant:
            if (const Type* t = TypeOf(pointee); t && t->op == OpTypeStruct)
                out.pushConstantBytes = (std::max)(out.pushConstantBytes, StructBytes(pointee));
            return true;
        case ScUniformConstant:
        case ScUniform:
        case ScStorageBuffer: return ResourceOf(v, pointee, dec, out, error);
        default: return true;
        }
    }

    uint32_t StructBytes(uint32_t structId)
    {
        std::vector<Member> scratch;
        const Type* t = TypeOf(structId);
        if (!t)
            return 0;
        const auto decsIt = memberDecorations.find(structId);
        uint32_t bytes = 0;
        for (uint32_t k = 0; k + 2 < t->length; ++k)
        {
            const MemberDecorations md =
                decsIt != memberDecorations.end() && k < decsIt->second.size() ? decsIt->second[k] : MemberDecorations{};
            const uint32_t offset = md.offset == kNone ? 0 : md.offset;
            scratch.clear();
            bytes = (std::max)(bytes, offset + Describe(Operand(*t, 2 + k), md, std::string(), offset, -1, scratch, 0));
        }
        return bytes;
    }

    bool StageVariable(const Variable& v, uint32_t pointee, const Decorations& dec, Reflection& out)
    {
        const bool input = v.storage == ScInput;
        if (dec.sample || dec.builtIn == 18)
            out.sampleShading = out.sampleShading || input;
        Signature s;
        s.patch = dec.patch;
        s.perPrimitive = dec.perPrimitive;
        if (dec.builtIn != kNone)
        {
            s.builtIn = dec.builtIn;
            s.systemValue = SystemValue::Other;
            s.semantic = "SV_BUILTIN" + std::to_string(dec.builtIn);
            for (const BuiltInInfo& b : kBuiltIns)
            {
                if (b.builtIn == dec.builtIn)
                {
                    s.systemValue = b.value;
                    s.semantic = b.semantic;
                }
            }
            if (dec.builtIn == 8)
            {
                s.systemValue = out.stage == Stage::Hull ? SystemValue::OutputControlPointId : SystemValue::GSInstanceId;
                s.semantic = out.stage == Stage::Hull ? "SV_OUTPUTCONTROLPOINTID" : "SV_GSINSTANCEID";
            }
            if (s.systemValue == SystemValue::Depth && depthMode != SystemValue::Depth)
            {
                s.systemValue = depthMode;
                s.semantic = depthMode == SystemValue::DepthGreaterEqual ? "SV_DEPTHGREATEREQUAL" : "SV_DEPTHLESSEQUAL";
            }
        }
        else if (dec.location != kNone)
        {
            const std::string& name = NameOf(v.id);
            const char* prefix = input ? "in.var." : "out.var.";
            if (StartsWith(name, prefix))
                SplitSemantic(name.substr(std::strlen(prefix)), s.semantic, s.index);
            else
                SplitSemantic(name, s.semantic, s.index);
            if (StartsWith(s.semantic, "SV_TARGET"))
                s.systemValue = SystemValue::Target;
            s.location = dec.location;
            s.locationWord = dec.locationWord;
        }
        else
            return true;

        // Per-vertex arrays of the tessellation, geometry and mesh stages: the element is the variable.
        uint32_t element = pointee;
        const Stage stage = out.stage;
        const bool arrayed = !dec.patch &&
            ((input && (stage == Stage::Hull || stage == Stage::Domain || stage == Stage::Geometry)) ||
                (!input && (stage == Stage::Hull || stage == Stage::Mesh)));
        if (arrayed)
        {
            const Type* t = TypeOf(element);
            if (t && (t->op == OpTypeArray || t->op == OpTypeRuntimeArray))
                element = Operand(*t, 2);
        }
        uint32_t locations = 1;
        for (int guard = 0; guard < 8; ++guard)
        {
            const Type* t = TypeOf(element);
            if (!t)
                break;
            if (t->op == OpTypeArray)
            {
                const uint32_t length = ConstantOf(Operand(*t, 3));
                // A built-in array (clip distances, tessellation factors) is one variable of that many components.
                if (s.builtIn != kNone)
                {
                    s.components = length;
                    s.type = ScalarOf(Operand(*t, 2));
                    break;
                }
                locations *= length ? length : 1;
                element = Operand(*t, 2);
            }
            else if (t->op == OpTypeMatrix)
            {
                locations *= Operand(*t, 3);
                element = Operand(*t, 2);
            }
            else if (t->op == OpTypeVector)
            {
                s.components = Operand(*t, 3);
                s.type = ScalarOf(element);
                break;
            }
            else
            {
                s.components = 1;
                s.type = ScalarOf(element);
                break;
            }
        }
        s.locations = locations;
        (input ? out.inputs : out.outputs).push_back(std::move(s));
        return true;
    }

    bool ResourceOf(const Variable& v, uint32_t pointee, const Decorations& dec, Reflection& out, std::string& error)
    {
        Resource r;
        r.name = NameOf(v.id);
        r.set = dec.set == kNone ? 0 : dec.set;
        r.setWord = dec.setWord;
        r.bindingWord = dec.bindingWord;
        if (dec.binding == kNone)
            return true;
        r.binding = dec.binding;

        uint32_t element = pointee;
        for (int guard = 0; guard < 8; ++guard)
        {
            const Type* t = TypeOf(element);
            if (!t)
                break;
            if (t->op == OpTypeArray)
            {
                const uint32_t length = ConstantOf(Operand(*t, 3));
                r.count = r.count ? r.count * length : 0;
                element = Operand(*t, 2);
            }
            else if (t->op == OpTypeRuntimeArray)
            {
                r.count = 0;
                element = Operand(*t, 2);
            }
            else
                break;
        }
        const Type* t = TypeOf(element);
        if (!t)
            return true;
        ResourceClass cls = ResourceClass::Unknown;
        switch (t->op)
        {
        case OpTypeSampler:
            r.kind = ResourceKind::Sampler;
            r.descriptor = Descriptor::Sampler;
            cls = ResourceClass::Sampler;
            break;
        case OpTypeImage:
        {
            const uint32_t dim = Operand(*t, 3);
            const bool arrayed = Operand(*t, 5) != 0;
            const bool ms = Operand(*t, 6) != 0;
            const bool storage = Operand(*t, 7) == 2;
            r.sampledType = ScalarOf(Operand(*t, 2));
            cls = storage ? ResourceClass::Uav : ResourceClass::Texture;
            if (dim == 5)
            {
                r.kind = storage ? ResourceKind::RWTypedBuffer : ResourceKind::TypedBuffer;
                r.descriptor = storage ? Descriptor::StorageTexelBuffer : Descriptor::UniformTexelBuffer;
                r.dimension = Dimension::Buffer;
                break;
            }
            r.kind = storage ? ResourceKind::RWTexture : ResourceKind::Texture;
            r.descriptor = storage ? Descriptor::StorageImage : Descriptor::SampledImage;
            switch (dim)
            {
            case 0: r.dimension = arrayed ? Dimension::Texture1DArray : Dimension::Texture1D; break;
            case 1:
                r.dimension = ms ? (arrayed ? Dimension::Texture2DMSArray : Dimension::Texture2DMS) :
                                   (arrayed ? Dimension::Texture2DArray : Dimension::Texture2D);
                break;
            case 2: r.dimension = Dimension::Texture3D; break;
            case 3: r.dimension = arrayed ? Dimension::TextureCubeArray : Dimension::TextureCube; break;
            default:
                error = "an image of a dimension Direct3D has no view for: " + r.name;
                return false;
            }
            break;
        }
        case OpTypeSampledImage:
            error = "a combined image sampler, which the Direct3D binding model has no register for: " + r.name;
            return false;
        case OpTypeAccelerationStructureKHR:
            r.kind = ResourceKind::AccelerationStructure;
            r.descriptor = Descriptor::AccelerationStructure;
            cls = ResourceClass::Texture;
            break;
        case OpTypeStruct:
            if (!BufferOf(v, element, r, cls))
                return true;
            break;
        default: return true;
        }

        constexpr char kCounterPrefix[] = "counter.var.";
        if (StartsWith(r.name, kCounterPrefix))
        {
            r.name = r.name.substr(sizeof(kCounterPrefix) - 1);
            r.kind = ResourceKind::Counter;
            cls = ResourceClass::Counter;
        }
        r.cls = cls;
        if (cls == ResourceClass::Counter)
        {
            // The register is the UAV's (Finish); a converted module keeps it in the binding as well.
            if (r.set == 0 && r.binding >= kBindingCounter && r.binding < kBindingLimit)
                r.reg = r.binding - kBindingCounter;
        }
        else if (r.set == 0 && !raw)
        {
            const uint32_t base = BindingBase(cls);
            const uint32_t span = r.count ? r.count : 1;
            if (r.binding >= kBindingLimit)
            {
                // A converted module's resource past every register class: nothing binds it.
                r.cls = ResourceClass::Unknown;
            }
            else if (r.binding >= base && r.binding - base + span <= RegisterLimit(cls))
                r.reg = r.binding - base;
            else
            {
                error = "binding " + std::to_string(r.binding) + " of " + r.name +
                    " lies outside the range of its register class";
                return false;
            }
        }
        out.resources.push_back(std::move(r));
        if (out.resources.back().kind == ResourceKind::ConstantBuffer ||
            out.resources.back().kind == ResourceKind::TextureBuffer)
        {
            const Resource& res = out.resources.back();
            ConstantBuffer cb;
            cb.name = res.name;
            cb.reg = res.reg;
            cb.set = res.set;
            cb.binding = res.binding;
            const Type* s = TypeOf(element);
            const auto namesIt = memberNames.find(element);
            const auto decsIt = memberDecorations.find(element);
            uint32_t bytes = 0;
            for (uint32_t k = 0; s && k + 2 < s->length; ++k)
            {
                const MemberDecorations md =
                    decsIt != memberDecorations.end() && k < decsIt->second.size() ? decsIt->second[k] : MemberDecorations{};
                const std::string name = namesIt != memberNames.end() && k < namesIt->second.size() ?
                    namesIt->second[k] : std::string();
                const uint32_t offset = md.offset == kNone ? 0 : md.offset;
                bytes = (std::max)(bytes, offset + Describe(Operand(*s, 2 + k), md, name, offset, -1, cb.members, 0));
            }
            cb.size = (bytes + 15) & ~15u;
            out.cbuffers.push_back(std::move(cb));
        }
        return true;
    }

    // A buffer block: a constant buffer, a tbuffer or one of the structured and byte address buffers. False for a
    // block that is none of them.
    bool BufferOf(const Variable& v, uint32_t structId, Resource& r, ResourceClass& cls)
    {
        const auto decIt = decorations.find(structId);
        const bool block = decIt != decorations.end() && decIt->second.block;
        const bool bufferBlock = decIt != decorations.end() && decIt->second.bufferBlock;
        if (v.storage == ScUniform && block)
        {
            r.kind = ResourceKind::ConstantBuffer;
            r.descriptor = Descriptor::UniformBuffer;
            cls = ResourceClass::CBuffer;
            return true;
        }
        if (v.storage != ScStorageBuffer && !(v.storage == ScUniform && bufferBlock))
            return false;
        r.descriptor = Descriptor::StorageBuffer;
        const std::string& typeName = NameOf(structId);
        const Type* s = TypeOf(structId);
        const uint32_t first = s && s->length > 2 ? Operand(*s, 2) : 0;
        const Type* firstType = TypeOf(first);
        const bool runtime = firstType && firstType->op == OpTypeRuntimeArray;
        if (runtime)
        {
            const auto stride = decorations.find(first);
            r.stride = stride != decorations.end() ? stride->second.arrayStride : 0;
        }
        bool readOnly = true;
        const auto decsIt = memberDecorations.find(structId);
        for (uint32_t k = 0; s && k + 2 < s->length; ++k)
        {
            if (decsIt == memberDecorations.end() || k >= decsIt->second.size() || !decsIt->second[k].nonWritable)
                readOnly = false;
        }
        struct Prefix
        {
            const char* text;
            ResourceKind kind;
        };
        static constexpr Prefix kPrefixes[] = {
            {"type.StructuredBuffer.", ResourceKind::StructuredBuffer},
            {"type.RWStructuredBuffer.", ResourceKind::RWStructuredBuffer},
            {"type.ByteAddressBuffer", ResourceKind::ByteAddressBuffer},
            {"type.RWByteAddressBuffer", ResourceKind::RWByteAddressBuffer},
            {"type.AppendStructuredBuffer.", ResourceKind::AppendBuffer},
            {"type.ConsumeStructuredBuffer.", ResourceKind::ConsumeBuffer},
            {"type.ACSBuffer.counter", ResourceKind::Counter},
        };
        bool named = false;
        for (const Prefix& p : kPrefixes)
        {
            if (StartsWith(typeName, p.text))
            {
                r.kind = p.kind;
                named = true;
                break;
            }
        }
        if (!named)
            r.kind = !runtime ? ResourceKind::TextureBuffer :
                readOnly      ? ResourceKind::StructuredBuffer :
                                ResourceKind::RWStructuredBuffer;
        if (r.kind == ResourceKind::ByteAddressBuffer || r.kind == ResourceKind::RWByteAddressBuffer)
            r.stride = 0;
        switch (r.kind)
        {
        case ResourceKind::StructuredBuffer:
        case ResourceKind::ByteAddressBuffer:
        case ResourceKind::TextureBuffer: cls = ResourceClass::Texture; break;
        case ResourceKind::Counter: cls = ResourceClass::Counter; break;
        default: cls = ResourceClass::Uav; break;
        }
        return true;
    }

    bool Finish(Reflection& out, std::string& error)
    {
        std::vector<Resource>& list = out.resources;
        // Counters take their UAV's register.
        for (Resource& r : list)
        {
            if (r.cls != ResourceClass::Counter || r.reg != kNoRegister)
                continue;
            for (const Resource& owner : list)
            {
                if (owner.cls == ResourceClass::Uav && owner.name == r.name && owner.set == r.set)
                    r.reg = owner.reg;
            }
        }
        // Sorted by binding; the constant buffers refer to their resource by index.
        std::vector<size_t> order(list.size());
        for (size_t i = 0; i < order.size(); ++i)
            order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            return list[a].set != list[b].set ? list[a].set < list[b].set : list[a].binding < list[b].binding;
        });
        std::vector<Resource> sorted;
        sorted.reserve(list.size());
        std::vector<uint32_t> where(list.size());
        for (size_t i = 0; i < order.size(); ++i)
        {
            where[order[i]] = uint32_t(i);
            sorted.push_back(std::move(list[order[i]]));
        }
        list = std::move(sorted);
        for (size_t i = 1; i < list.size(); ++i)
        {
            const Resource& prev = list[i - 1];
            Resource& cur = list[i];
            if (cur.set != prev.set || cur.binding != prev.binding)
                continue;
            // Two views of one storage buffer (da_raw_buffer.h) are one descriptor.
            if (cur.descriptor != Descriptor::StorageBuffer || prev.descriptor != cur.descriptor || prev.count != cur.count)
            {
                error = "two resources share binding " + std::to_string(cur.binding) + ": " + prev.name + ", " + cur.name;
                return false;
            }
            cur.aliasOf = prev.aliasOf >= 0 ? prev.aliasOf : int32_t(i - 1);
        }
        // The constant buffers were added in variable order; their resources moved.
        size_t next = 0;
        for (size_t i = 0; i < where.size(); ++i)
        {
            const Resource& r = list[where[i]];
            if (r.kind == ResourceKind::ConstantBuffer || r.kind == ResourceKind::TextureBuffer)
            {
                if (next < out.cbuffers.size())
                    out.cbuffers[next++].resource = where[i];
            }
        }
        std::stable_sort(out.cbuffers.begin(), out.cbuffers.end(), [](const ConstantBuffer& a, const ConstantBuffer& b) {
            return a.set != b.set ? a.set < b.set : a.binding < b.binding;
        });
        return true;
    }
};
} // namespace

uint64_t AbilityOf(uint32_t capability)
{
    for (const CapabilityInfo& c : kCapabilities)
    {
        if (c.capability == capability)
            return c.ability;
    }
    const bool base =
        std::find(std::begin(kBaseCapabilities), std::end(kBaseCapabilities), capability) != std::end(kBaseCapabilities);
    return base ? 0 : AbilityUnknown;
}

namespace
{
// The variables the functions of a module reach: DXC's legalized code reads and writes a resource through these
// instructions alone, each naming the variable at a fixed operand.
std::unordered_set<uint32_t> UsedVariables(const std::vector<uint32_t>& words)
{
    using namespace spirv;
    std::unordered_set<uint32_t> used;
    bool body = false;
    Walk(words.data(), words.size(), [&](const Instruction& in) {
        const uint32_t* o = words.data() + in.word;
        body = body || in.op == OpFunction;
        if (!body)
            return true;
        switch (in.op)
        {
        case OpLoad:
        case OpAccessChain:
        case OpInBoundsAccessChain:
        case OpPtrAccessChain:
        case OpImageTexelPointer:
        case OpArrayLength:
        case OpCopyObject:
            if (in.length > 3)
                used.insert(o[3]);
            break;
        case OpStore:
        case OpAtomicStore:
            if (in.length > 1)
                used.insert(o[1]);
            break;
        case OpCopyMemory:
            if (in.length > 2)
            {
                used.insert(o[1]);
                used.insert(o[2]);
            }
            break;
        case OpFunctionCall:
            for (uint32_t k = 4; k < in.length; ++k)
                used.insert(o[k]);
            break;
        default:
            if (in.op >= OpAtomicLoad && in.op <= OpAtomicXor && in.length > 3)
                used.insert(o[3]);
            break;
        }
        return true;
    });
    return used;
}

// The module without the variables of `dead`: their instruction, their names and decorations, and their place in the
// entry point's interface.
bool RemoveVariables(std::vector<uint32_t>& words, const std::unordered_set<uint32_t>& dead)
{
    using namespace spirv;
    std::vector<uint32_t> kept(words.begin(), words.begin() + kHeaderWords);
    kept.reserve(words.size());
    const bool whole = Walk(words.data(), words.size(), [&](const Instruction& in) {
        const uint32_t* o = words.data() + in.word;
        const bool named = in.op == OpName || in.op == OpDecorate || in.op == OpDecorateId || in.op == OpDecorateString;
        if ((in.op == OpVariable && in.length > 2 && dead.count(o[2])) || (named && in.length > 1 && dead.count(o[1])))
            return true;
        if (in.op != OpEntryPoint)
        {
            kept.insert(kept.end(), o, o + in.length);
            return true;
        }
        // The interface follows the entry's name, whose last word is the one whose highest byte is zero.
        uint32_t k = 3;
        while (k < in.length && o[k] >> 24)
            ++k;
        const size_t start = kept.size();
        kept.insert(kept.end(), o, o + (std::min)(k + 1, in.length));
        for (++k; k < in.length; ++k)
        {
            if (!dead.count(o[k]))
                kept.push_back(o[k]);
        }
        kept[start] = uint32_t(kept.size() - start) << 16 | OpEntryPoint;
        return true;
    });
    if (whole)
        words.swap(kept);
    return whole;
}
} // namespace

bool spirv::AssignRegisters(std::vector<uint32_t>& words, std::string& error)
{
    Reflection module;
    Reader reader(words.data(), words.size(), true);
    if (!reader.Run(module, error))
        return false;
    const std::unordered_set<uint32_t> used = UsedVariables(words);
    std::unordered_set<uint32_t> dead;
    // The variable of a resource is the target of its Binding decoration.
    const auto variable = [&](const Resource& r) { return words[r.bindingWord - 2]; };
    std::vector<Resource>& list = module.resources;
    constexpr size_t kClasses = 4;
    std::vector<bool> taken[kClasses];
    for (size_t c = 0; c < kClasses; ++c)
        taken[c].assign(RegisterLimit(ResourceClass(c)), false);
    const auto span = [](const Resource& r) { return r.count ? r.count : 1u; };
    const auto take = [&](Resource& r, uint32_t reg) {
        const size_t c = size_t(r.cls);
        if (reg + span(r) > taken[c].size())
            return false;
        for (uint32_t i = 0; i < span(r); ++i)
        {
            if (taken[c][reg + i])
                return false;
        }
        for (uint32_t i = 0; i < span(r); ++i)
            taken[c][reg + i] = true;
        r.reg = reg;
        return true;
    };

    // A register named in the source arrives as its class's shift plus the register, and stays reserved whether the
    // shader reads it or not (-flegacy-resource-reservation of the Direct3D path).
    std::vector<Resource*> implicit;
    for (Resource& r : list)
    {
        if (r.set != 0 || r.aliasOf >= 0 || r.cls == ResourceClass::Counter || r.cls == ResourceClass::Unknown ||
            !r.bindingWord)
            continue;
        if (r.binding < kShiftCBuffer)
        {
            // The Direct3D compiler gives a register only to a resource the shader reads.
            if (used.count(variable(r)))
                implicit.push_back(&r);
            continue;
        }
        const uint32_t shift = r.binding / kShiftCBuffer * kShiftCBuffer;
        if (ShiftOf(r.cls) != shift || !take(r, r.binding - shift))
        {
            error = "register " + std::to_string(r.binding - shift) + " of " + r.name +
                " is not a free register of its class";
            return false;
        }
    }

    // The 4-wide view of a raw buffer (da_raw_buffer.h) declares no register: it is "<name>_v4" and takes <name>'s.
    std::unordered_map<const Resource*, const Resource*> views;
    constexpr char kViewSuffix[] = "_v4";
    constexpr size_t kViewSuffixSize = sizeof(kViewSuffix) - 1;
    for (const Resource* r : implicit)
    {
        if (r->name.size() <= kViewSuffixSize || r->name.compare(r->name.size() - kViewSuffixSize, kViewSuffixSize,
                                                     kViewSuffix))
            continue;
        const std::string owner = r->name.substr(0, r->name.size() - kViewSuffixSize);
        for (const Resource& o : list)
        {
            if (o.set == 0 && o.name == owner && o.cls == r->cls && o.aliasOf < 0 && &o != r)
                views[r] = &o;
        }
    }
    std::erase_if(implicit, [&](const Resource* r) { return views.count(r) != 0; });

    // A resource without a register takes the lowest free one of its class, in the order of declaration; the global
    // constant buffer comes first, as the Direct3D compiler makes it before any other.
    std::stable_sort(implicit.begin(), implicit.end(), [](const Resource* a, const Resource* b) {
        const bool ga = a->name == "$Globals", gb = b->name == "$Globals";
        return ga != gb ? ga : a->bindingWord < b->bindingWord;
    });
    for (Resource* r : implicit)
    {
        bool placed = false;
        for (uint32_t reg = 0; !placed && reg < RegisterLimit(r->cls); ++reg)
            placed = take(*r, reg);
        if (!placed)
        {
            error = "no register of its class is free for " + r->name;
            return false;
        }
    }

    uint32_t unbound = kBindingLimit;
    for (Resource& r : list)
    {
        if (!r.bindingWord)
            continue;
        if (!used.count(variable(r)))
            dead.insert(variable(r));
        if (r.set != 0)
            continue;
        uint32_t binding = kBindingLimit;
        const auto view = views.find(&r);
        if (view != views.end() && view->second->reg != kNoRegister)
            binding = BindingBase(r.cls) + view->second->reg;
        else if (r.aliasOf >= 0)
            binding = words[list[size_t(r.aliasOf)].bindingWord];
        else if (r.cls == ResourceClass::Counter)
        {
            // A counter sits above the UAVs at its UAV's register; one whose UAV the compiler removed binds nothing.
            binding = unbound++;
            for (const Resource& owner : list)
            {
                if (owner.cls == ResourceClass::Uav && owner.name == r.name && owner.set == 0 && owner.aliasOf < 0)
                    binding = kBindingCounter + owner.reg;
            }
        }
        else if (r.reg != kNoRegister)
            binding = BindingBase(r.cls) + r.reg;
        else
            binding = unbound++;
        words[r.bindingWord] = binding;
    }
    if (!RemoveVariables(words, dead))
    {
        error = "malformed SPIR-V";
        return false;
    }
    return true;
}

bool Reflect(const uint32_t* words, size_t count, Reflection& out, std::string& error)
{
    Reader reader(words, count);
    return reader.Run(out, error);
}

void MarkReadMembers(const uint32_t* words, size_t count, Reflection& reflection)
{
    using namespace spirv;
    struct Buffer
    {
        uint32_t variable = 0;
        std::vector<Member*> members;
    };
    std::vector<Buffer> buffers;
    for (ConstantBuffer& cb : reflection.cbuffers)
    {
        const Resource& r = reflection.resources[cb.resource];
        if (r.count != 1 || r.bindingWord < kHeaderWords + 2 || r.bindingWord >= count)
            continue;
        // The variable of a resource is the target of its Binding decoration.
        Buffer& buffer = buffers.emplace_back();
        buffer.variable = words[r.bindingWord - 2];
        for (Member& m : cb.members)
        {
            if (m.parent >= 0)
                continue;
            m.read = false;
            buffer.members.push_back(&m);
        }
    }
    if (buffers.empty())
        return;

    // The value of a constant by its id. No module has more ids than words.
    std::vector<uint32_t> values((std::min<size_t>)(words[3], count), kNone);
    bool body = false;
    const bool whole = Walk(words, count, [&](const Instruction& in) {
        const uint32_t* o = words + in.word;
        if (in.op == OpConstant && in.length == 4 && o[2] < values.size())
            values[o[2]] = o[3];
        body = body || in.op == OpFunction;
        if (!body)
            return true;
        // A chain names the member it goes into by a constant. Whatever else names the variable - or a number that
        // happens to be equal to its id - may read all of it.
        const bool chain = (in.op == OpAccessChain || in.op == OpInBoundsAccessChain) && in.length > 4;
        for (uint32_t k = 1; k < in.length; ++k)
        {
            for (Buffer& buffer : buffers)
            {
                if (o[k] != buffer.variable)
                    continue;
                const uint32_t member = chain && k == 3 && o[4] < values.size() ? values[o[4]] : kNone;
                if (member < buffer.members.size())
                {
                    buffer.members[member]->read = true;
                    continue;
                }
                for (Member* m : buffer.members)
                    m->read = true;
            }
        }
        return true;
    });
    if (whole)
        return;
    for (Buffer& buffer : buffers)
    {
        for (Member* m : buffer.members)
            m->read = true;
    }
}
} // namespace gvk::shader
