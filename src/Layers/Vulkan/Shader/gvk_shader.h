// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The shader front of the Vulkan renderer: HLSL to SPIR-V through DXC (gvk_shader_compile.cpp), the reflection of a
// SPIR-V module (gvk_spirv_reflect.cpp) and the container the renderer stores and ships (gvk_shader_container.cpp).
// Nothing here names a Direct3D type: the reflection is read from the SPIR-V alone. The contract, the container layout
// and the compiler arguments are written down in docs/dead-air/vulkan-native/SHADERS.md.
//
// Bindings. Every module is compiled with one register shift per class and automatic shifting, so the binding DXC
// writes is the class base plus the HLSL register (b0 -> 0, t0 -> 16, s0 -> 48, u0 -> 64). A UAV counter is the
// one exception: DXC gives it the lowest free binding of its set, and the reflection pairs it with its UAV by name.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace gvk::shader
{
// ---- registers and bindings ---------------------------------------------------------------------

enum class ResourceClass : uint8_t
{
    CBuffer = 0, // b
    Texture = 1, // t: textures, read-only buffers, acceleration structures
    Sampler = 2, // s
    Uav = 3,     // u
    Counter = 4, // the counter of an append, consume or counted structured UAV
    Unknown = 0xFF,
};

constexpr uint32_t kBindingCBuffer = 0;  // b0..b15
constexpr uint32_t kBindingTexture = 16; // t0..t31
constexpr uint32_t kBindingSampler = 48; // s0..s15
constexpr uint32_t kBindingUav = 64;     // u0..u7
constexpr uint32_t kBindingCounter = 72; // counters of u0..u7 in modules converted from the first container
constexpr uint32_t kBindingLimit = 96;   // the first binding of a resource without a class (converted modules)
constexpr uint32_t kNoRegister = ~0u;

// The binding of a register of a class (kBindingLimit for Unknown).
uint32_t BindingBase(ResourceClass cls);
// The number of registers of a class the bindings leave room for.
uint32_t RegisterLimit(ResourceClass cls);

// ---- reflection ---------------------------------------------------------------------------------

enum class Stage : uint8_t
{
    Vertex,
    Pixel,
    Geometry,
    Hull,
    Domain,
    Compute,
    Mesh,
    Task,
    Unknown = 0xFF,
};

// What the HLSL declaration was, as far as the module tells it.
enum class ResourceKind : uint8_t
{
    ConstantBuffer,
    TextureBuffer,         // tbuffer
    Texture,               // Texture1D..TextureCubeArray
    TypedBuffer,           // Buffer<T>
    StructuredBuffer,
    ByteAddressBuffer,
    Sampler,
    RWTexture,
    RWTypedBuffer,
    RWStructuredBuffer,
    RWByteAddressBuffer,
    AppendBuffer,
    ConsumeBuffer,
    Counter,
    AccelerationStructure,
};

enum class Dimension : uint8_t
{
    None,
    Buffer,
    Texture1D,
    Texture1DArray,
    Texture2D,
    Texture2DArray,
    Texture2DMS,
    Texture2DMSArray,
    Texture3D,
    TextureCube,
    TextureCubeArray,
};

// The Vulkan descriptor a resource takes; the values are VkDescriptorType's.
enum class Descriptor : uint8_t
{
    Sampler = 0,
    SampledImage = 2,
    StorageImage = 3,
    UniformTexelBuffer = 4,
    StorageTexelBuffer = 5,
    UniformBuffer = 6,
    StorageBuffer = 7,
    AccelerationStructure = 15, // VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR
};

enum class ScalarType : uint8_t
{
    Void,
    Bool,
    Int,
    UInt,
    Float,
    Half,
    Double,
    Int16,
    UInt16,
    Int64,
    UInt64,
};

enum class TypeClass : uint8_t
{
    Scalar,
    Vector,
    MatrixRows,    // HLSL row_major (the engine's -Zpr default)
    MatrixColumns, // HLSL column_major
    Struct,
};

struct Resource
{
    std::string name;     // the HLSL name; a counter carries its UAV's name
    ResourceClass cls = ResourceClass::Unknown;
    ResourceKind kind = ResourceKind::Texture;
    Dimension dimension = Dimension::None;
    Descriptor descriptor = Descriptor::SampledImage;
    ScalarType sampledType = ScalarType::Void; // the element of a texture or typed buffer
    uint32_t set = 0;
    uint32_t binding = 0;
    uint32_t reg = kNoRegister; // the HLSL register of its class
    uint32_t count = 1;         // array size; 0 = unbounded
    uint32_t stride = 0;        // element size of a structured buffer
    int32_t aliasOf = -1;       // another view of the same buffer at the same binding (index into resources)
    uint32_t bindingWord = 0;   // word index of the Binding literal in the module
    uint32_t setWord = 0;       // word index of the DescriptorSet literal (0 = none)
};

// A member of a constant buffer. The list is depth first: a structure's members follow it with `parent` set and
// their name joined to the structure's by a dot; the offsets are from the start of the buffer.
struct Member
{
    std::string name;
    uint32_t offset = 0;
    uint32_t size = 0; // bytes the member covers, the last element unpadded (Direct3D's variable size)
    TypeClass cls = TypeClass::Scalar;
    ScalarType type = ScalarType::Float;
    uint32_t rows = 1;
    uint32_t columns = 1;
    uint32_t elements = 0; // array size, 0 for a single value
    uint32_t members = 0;  // members of a structure
    int32_t parent = -1;   // index of the enclosing structure in the list
    bool read = true;      // the module's code reads it, once MarkReadMembers looked
};

struct ConstantBuffer
{
    std::string name;
    uint32_t reg = kNoRegister;
    uint32_t set = 0;
    uint32_t binding = 0;
    uint32_t size = 0; // rounded up to 16 bytes
    uint32_t resource = 0; // index of its entry in Reflection::resources
    std::vector<Member> members;
};

// System values by Direct3D's D3D_NAME numbers; the compute and tessellation control values that are no signature
// element have numbers of their own.
enum class SystemValue : uint32_t
{
    None = 0,
    Position = 1,
    ClipDistance = 2,
    CullDistance = 3,
    RenderTargetArrayIndex = 4,
    ViewportArrayIndex = 5,
    VertexId = 6,
    PrimitiveId = 7,
    InstanceId = 8,
    IsFrontFace = 9,
    SampleIndex = 10,
    TessFactor = 11,       // the edge factors (Direct3D splits them by domain)
    InsideTessFactor = 12,
    Barycentrics = 23,
    ShadingRate = 24,
    CullPrimitive = 25,
    Target = 64,
    Depth = 65,
    Coverage = 66,
    DepthGreaterEqual = 67,
    DepthLessEqual = 68,
    StencilRef = 69,
    InnerCoverage = 70,
    DispatchThreadId = 1000,
    GroupId,
    GroupThreadId,
    GroupIndex,
    OutputControlPointId,
    GSInstanceId,
    DomainLocation,
    ViewId,
    DrawParameter, // BaseVertex, BaseInstance, DrawIndex: what DXC adds for nonzero bases, no HLSL semantic
    Other,
};

// A stage input or output: one variable of the module, which covers `locations` consecutive locations (and
// semantic indices) for arrays and matrices.
struct Signature
{
    std::string semantic; // upper case, no index ("TEXCOORD", "SV_TARGET", "SV_POSITION")
    uint32_t index = 0;
    SystemValue systemValue = SystemValue::None;
    uint32_t location = ~0u; // ~0 for a built-in
    uint32_t locations = 1;
    uint32_t components = 1;
    ScalarType type = ScalarType::Float;
    uint32_t builtIn = ~0u; // SPIR-V BuiltIn, ~0 for a user variable
    uint32_t locationWord = 0; // word index of the Location literal (0 = none), for linking stages by semantic
    bool patch = false;     // a patch constant (hull outputs, domain inputs)
    bool perPrimitive = false; // a mesh shader's per-primitive output
};

// Abilities a module asks of the device (from its OpCapability list).
enum Ability : uint64_t
{
    AbilityGeometry = 1ull << 0,
    AbilityTessellation = 1ull << 1,
    AbilityFloat16 = 1ull << 2,
    AbilityFloat64 = 1ull << 3,
    AbilityInt64 = 1ull << 4,
    AbilityInt64Atomics = 1ull << 5,
    AbilityInt16 = 1ull << 6,
    AbilityInt8 = 1ull << 7,
    AbilityClipDistance = 1ull << 8,
    AbilityCullDistance = 1ull << 9,
    AbilityCubeArray = 1ull << 10,
    AbilitySampleRate = 1ull << 11,
    AbilityMinLod = 1ull << 12,
    AbilityStorageExtendedFormats = 1ull << 13,
    AbilityGeometryStreams = 1ull << 14,
    AbilityReadWithoutFormat = 1ull << 15,
    AbilityWriteWithoutFormat = 1ull << 16,
    AbilityMultiViewport = 1ull << 17,
    AbilityShaderLayer = 1ull << 18,
    AbilityShaderViewportIndex = 1ull << 19,
    AbilityDrawParameters = 1ull << 20,
    AbilityRayQuery = 1ull << 21,
    AbilityStencilExport = 1ull << 22,
    AbilityViewportIndexLayer = 1ull << 23,
    AbilityFullyCovered = 1ull << 24,
    AbilityMeshShading = 1ull << 25,
    AbilityInterlock = 1ull << 26,
    AbilityGroupNonUniform = 1ull << 27,
    AbilityImageGatherExtended = 1ull << 28,
    AbilityDerivativeControl = 1ull << 29,
    AbilityDemoteToHelper = 1ull << 30,
    AbilityRuntimeDescriptorArray = 1ull << 31,
    AbilityNonUniformIndexing = 1ull << 32, // descriptor arrays indexed by a non-uniform or dynamic value
    AbilityBufferAddress = 1ull << 33,      // buffers by device address
    AbilityUnknown = 1ull << 63, // a capability this list does not name
};

struct Reflection
{
    Stage stage = Stage::Unknown;
    std::string entry;
    std::vector<Resource> resources;      // by binding, sorted
    std::vector<ConstantBuffer> cbuffers; // in binding order
    std::vector<Signature> inputs;
    std::vector<Signature> outputs;
    uint32_t groupSize[3]{};       // compute, mesh and task shaders
    uint32_t pushConstantBytes = 0;
    uint64_t abilities = 0;        // Ability bits
    std::vector<uint32_t> capabilities; // OpCapability values as declared
    std::vector<std::string> extensions;
    bool sampleShading = false;    // SV_SampleIndex or a sample-qualified input: the pixel shader runs per sample
    bool depthReplacing = false;
};

// Reads a SPIR-V module. False with `error` for a module that is not SPIR-V, is malformed, has no entry point or
// declares a resource the binding model has no place for.
bool Reflect(const uint32_t* words, size_t count, Reflection& out, std::string& error);
// Finds which top-level members of its constant buffers the code of a module reads (Member::read). A shader declares the
// constants of every header it includes and reads a few of them; the declarations alone do not tell which. The container
// does not store the answer: it follows from the module.
void MarkReadMembers(const uint32_t* words, size_t count, Reflection& reflection);
// The ability a SPIR-V capability asks of the device: 0 for one every Vulkan 1.3 device has, AbilityUnknown for one
// this list does not name.
uint64_t AbilityOf(uint32_t capability);

// ---- the compiler -------------------------------------------------------------------------------

enum CompileFlags : uint32_t
{
    CompileDebugInfo = 1u << 0,        // -Zi
    CompileWarningsAsErrors = 1u << 1, // -WX
    CompileSkipOptimization = 1u << 2, // -Od
    CompileOptimizeMore = 1u << 3,     // -O3
    CompilePreprocessOnly = 1u << 4,   // -P: `text` receives the preprocessed source, no module
};

struct Define
{
    const char* name = nullptr;
    const char* value = nullptr; // null = "1"
};

// Fills `text` with the contents of an included file; false = not found. DXC offers the path relative to the
// including file first, then the include directories.
using IncludeFn = bool (*)(void* user, const char* file, std::string& text);

struct CompileRequest
{
    const char* source = nullptr;
    size_t size = 0;
    const char* name = nullptr;   // file name for messages and relative includes
    const char* entry = nullptr;
    const char* target = nullptr; // "vs_6_6", "ps_6_6", "cs_6_5", "ms_6_5", ...
    const Define* defines = nullptr;
    uint32_t defineCount = 0;
    uint32_t flags = 0;           // CompileFlags
    // The language version, 0 = what the files state: 2021 when the source and every file it can include carry
    // "#pragma hlsl 2021", else 2018 (the original game's shaders and those of mods written for them).
    uint32_t hlsl = 0;
    const wchar_t* const* args = nullptr; // further DXC arguments, passed as they are
    uint32_t argCount = 0;
    IncludeFn include = nullptr;  // null: a self-contained source
    void* user = nullptr;
};

struct CompileResult
{
    std::vector<uint32_t> spirv;
    std::string text;     // CompilePreprocessOnly
    std::string messages; // warnings and errors
};

// The arguments every compile of the renderer carries (docs/dead-air/vulkan-native/SHADERS.md section 3).
const wchar_t* const* CompileArguments(uint32_t& count);
// Loads dxcompiler.dll from `folder` (null: the executable's folder) once per process. Compile calls it with null
// when nothing is loaded yet. False with `reason` when the library or its entry point is missing.
bool LoadCompiler(const wchar_t* folder, std::string& reason);
// "1.10.2611.19"-style version of the loaded compiler, "" without one.
const char* CompilerVersion();
// What the compiler is run with for a request: the source's name, then the arguments in their order.
std::vector<std::wstring> CommandOf(const CompileRequest& request);
// Thread-safe; one DXC instance per thread. False with the compiler's messages on failure.
bool Compile(const CompileRequest& request, CompileResult& result);

// ---- the container ------------------------------------------------------------------------------

// Container v2 (docs/dead-air/vulkan-native/SHADERS.md section 5): a header, the entry point, the reflection
// block and the SPIR-V. Little endian, every section aligned to 4 bytes.
constexpr uint32_t kContainerMagic = 0x32565A47; // "GZV2"
constexpr uint32_t kContainerVersion = 2;

struct ContainerView
{
    Stage stage = Stage::Unknown;
    const uint32_t* spirv = nullptr; // points into the bytes given to ReadContainer
    size_t spirvWords = 0;
    Reflection reflection;
};

// Writes a container of a module and its reflection.
void WriteContainer(const Reflection& reflection, const uint32_t* spirv, size_t spirvWords, std::vector<uint8_t>& out);
// Reads a container in one pass with every bound checked; false with `error` for anything damaged, truncated or of
// another version. The SPIR-V stays where it is: `bytes` must outlive the view.
bool ReadContainer(const void* bytes, size_t size, ContainerView& out, std::string& error);
// The container's magic and version, without reading the rest.
bool IsContainer(const void* bytes, size_t size);
} // namespace gvk::shader
