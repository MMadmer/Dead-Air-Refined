// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The SPIR-V words the reflection reads (a subset of the SPIR-V 1.6 specification) and a bounds-checked walk over
// a module's instructions. Shared by the reflection and by the tools that patch modules (pack_convert).
#pragma once

#include "gvk_shader.h"

namespace gvk::shader::spirv
{
constexpr uint32_t kMagic = 0x07230203;
constexpr size_t kHeaderWords = 5;

enum Op : uint32_t
{
    OpSourceExtension = 4,
    OpName = 5,
    OpMemberName = 6,
    OpExtension = 10,
    OpEntryPoint = 15,
    OpExecutionMode = 16,
    OpCapability = 17,
    OpTypeVoid = 19,
    OpTypeBool = 20,
    OpTypeInt = 21,
    OpTypeFloat = 22,
    OpTypeVector = 23,
    OpTypeMatrix = 24,
    OpTypeImage = 25,
    OpTypeSampler = 26,
    OpTypeSampledImage = 27,
    OpTypeArray = 28,
    OpTypeRuntimeArray = 29,
    OpTypeStruct = 30,
    OpTypePointer = 32,
    OpConstant = 43,
    OpSpecConstant = 50,
    OpFunction = 54,
    OpFunctionCall = 57,
    OpVariable = 59,
    OpImageTexelPointer = 60,
    OpLoad = 61,
    OpStore = 62,
    OpCopyMemory = 63,
    OpAccessChain = 65,
    OpInBoundsAccessChain = 66,
    OpPtrAccessChain = 67,
    OpArrayLength = 68,
    OpDecorate = 71,
    OpMemberDecorate = 72,
    OpCopyObject = 83,
    OpAtomicLoad = 227,
    OpAtomicStore = 228,
    OpAtomicXor = 242,
    OpExecutionModeId = 331,
    OpDecorateId = 332,
    OpDecorateString = 5632,
    OpTypeAccelerationStructureKHR = 5341,
};

enum Decoration : uint32_t
{
    DecRelaxedPrecision = 0,
    DecBlock = 2,
    DecBufferBlock = 3,
    DecRowMajor = 4,
    DecColMajor = 5,
    DecArrayStride = 6,
    DecMatrixStride = 7,
    DecBuiltIn = 11,
    DecFlat = 14,
    DecPatch = 15,
    DecSample = 17,
    DecNonWritable = 24,
    DecLocation = 30,
    DecBinding = 33,
    DecDescriptorSet = 34,
    DecOffset = 35,
    DecPerPrimitive = 5271,
};

enum StorageClass : uint32_t
{
    ScUniformConstant = 0,
    ScInput = 1,
    ScUniform = 2,
    ScOutput = 3,
    ScPushConstant = 9,
    ScStorageBuffer = 12,
};

enum ExecutionModel : uint32_t
{
    EmVertex = 0,
    EmTessControl = 1,
    EmTessEval = 2,
    EmGeometry = 3,
    EmFragment = 4,
    EmGLCompute = 5,
    EmTask = 5364,
    EmMesh = 5365,
    EmTaskEXT = 5267,
    EmMeshEXT = 5268,
};

enum ExecutionMode : uint32_t
{
    ModeDepthReplacing = 12,
    ModeDepthGreater = 14,
    ModeDepthLess = 15,
    ModeLocalSize = 17,
    ModeLocalSizeId = 38,
};

// An instruction of a module: its opcode, its word count and where it starts.
struct Instruction
{
    uint32_t op = 0;
    uint32_t length = 0;
    size_t word = 0;
};

// Walks the instructions after the header. `visit(const Instruction&)` returns false to stop. False when an
// instruction's length is zero or runs past the end.
template <typename Visit>
bool Walk(const uint32_t* words, size_t count, Visit&& visit)
{
    for (size_t i = kHeaderWords; i < count;)
    {
        const uint32_t length = words[i] >> 16;
        if (!length || length > count - i)
            return false;
        if (!visit(Instruction{words[i] & 0xFFFFu, length, i}))
            return true;
        i += length;
    }
    return true;
}

// The string literal that starts at `word` of an instruction ending before `end`; empty when it has no terminator.
std::string LiteralString(const uint32_t* words, size_t word, size_t end);

// The stage of an execution model; Stage::Unknown for one the binding model does not take.
Stage StageOf(uint32_t model);

// The register shifts of the compile (gvk_shader_compile.cpp): a register named in the source arrives as its class's
// shift plus the register, a resource without one as the compiler's own small binding.
constexpr uint32_t kShiftCBuffer = 1000;
constexpr uint32_t kShiftTexture = 2000;
constexpr uint32_t kShiftSampler = 3000;
constexpr uint32_t kShiftUav = 4000;
uint32_t ShiftOf(ResourceClass cls);

// Gives every resource of set 0 the binding class base plus the register the Direct3D compiler would give it
// (SHADERS.md, "Registers"): a named register as named and reserved even when the shader never reads it, every other
// resource the shader reads the lowest free register of its class in the order of declaration, the 4-wide view
// "<name>_v4" of a raw buffer (da_raw_buffer.h) <name>'s, a counter its UAV's above the UAVs. The resource variables no function reads are removed from the module (the compile keeps them,
// -fspv-preserve-bindings, for the reservation). False with `error` when a class runs out of registers.
bool AssignRegisters(std::vector<uint32_t>& words, std::string& error);
} // namespace gvk::shader::spirv
