// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Writes a SPIR-V module of one compute shader, instruction by instruction. Types and constants that are asked for twice
// are one.
#pragma once

#include "xrCore/xrCore.h"

#include <initializer_list>
#include <map>
#include <span>
#include <vector>

namespace effects::card
{
// The name of a result, a type or a constant of the module; none is zero.
class Id
{
    u32 m_number = 0;

public:
    constexpr Id() = default;
    constexpr explicit Id(const u32 number) : m_number(number) {}
    constexpr operator u32() const { return m_number; }
    constexpr explicit operator bool() const { return m_number != 0; }
};

// The numbers of the SPIR-V specification.
enum class Do : u16
{
    ExtInstImport = 11, ExtInst = 12, MemoryModel = 14, EntryPoint = 15, ExecutionMode = 16, Capability = 17,
    TypeVoid = 19, TypeBool = 20, TypeInt = 21, TypeFloat = 22, TypeVector = 23, TypeImage = 25, TypeSampler = 26,
    TypeSampledImage = 27,
    TypeArray = 28, TypeRuntimeArray = 29, TypeStruct = 30, TypePointer = 32, TypeFunction = 33,
    ConstantTrue = 41, ConstantFalse = 42, Constant = 43, ConstantComposite = 44, ConstantNull = 46,
    Function = 54, FunctionEnd = 56, Variable = 59, Load = 61, Store = 62, AccessChain = 65,
    Decorate = 71, MemberDecorate = 72, CompositeConstruct = 80, CompositeExtract = 81,
    SampledImage = 86, ImageSampleExplicitLod = 88, ImageFetch = 95,
    ConvertFToU = 109, ConvertFToS = 110, ConvertSToF = 111, ConvertUToF = 112, Bitcast = 124,
    FNegate = 127, IAdd = 128, FAdd = 129, ISub = 130, FSub = 131, IMul = 132, FMul = 133, UDiv = 134, FDiv = 136, UMod = 137,
    LogicalEqual = 164, LogicalNotEqual = 165, LogicalOr = 166, LogicalAnd = 167, LogicalNot = 168, Select = 169,
    IEqual = 170, INotEqual = 171, UGreaterThan = 172, UGreaterThanEqual = 174, ULessThan = 176, SLessThan = 177,
    FOrdEqual = 180, FOrdLessThan = 184, FOrdLessThanEqual = 188,
    ShiftRightLogical = 194, ShiftRightArithmetic = 195, ShiftLeftLogical = 196, BitwiseOr = 197, BitwiseXor = 198,
    BitwiseAnd = 199, Not = 200, BitCount = 205,
    ControlBarrier = 224, AtomicIAdd = 234, AtomicUMin = 237, AtomicUMax = 239, AtomicOr = 241,
    Phi = 245, LoopMerge = 246, SelectionMerge = 247, Label = 248, Branch = 249, BranchConditional = 250, Return = 253,
    GroupNonUniformElect = 333, GroupNonUniformFMin = 355, GroupNonUniformFMax = 358,
};

// And those of its set of functions GLSL.std.450.
enum class Math : u32
{
    RoundEven = 2, FAbs = 4, Floor = 8, Sin = 13, Cos = 14, Asin = 16, Acos = 17, Atan2 = 25, Exp2 = 29, Log2 = 30, Sqrt = 31,
    FMin = 37, UMin = 38, SMin = 39, FMax = 40, UMax = 41, SMax = 42, SClamp = 45, PackHalf2x16 = 58,
    UnpackHalf2x16 = 62,
};

enum class Storage : u32
{
    UniformConstant = 0,
    Input = 1,
    Uniform = 2,
    Workgroup = 4,
    Function = 7,
    StorageBuffer = 12,
};

class Module
{
    std::vector<u32> m_capabilities, m_decorations, m_globals, m_variables, m_code;
    std::map<std::vector<u32>, Id> m_known; // types and constants
    std::vector<u32> m_interface;
    u32 m_next = 1;
    Id m_math, m_void, m_function;

    static void write(std::vector<u32>& to, Do what, std::span<const u32> operands);
    Id known(Do what, Id type, std::span<const u32> operands);

public:
    const Id truth, word, number; // bool, 32 bits without a sign, float

    Module();

    Id make_id() { return Id(m_next++); }
    void allow(u32 capability);
    void decorate(Id target, std::initializer_list<u32> what);
    void decorate_member(Id structure, u32 member, std::initializer_list<u32> what);

    Id type(Do what, std::initializer_list<u32> operands);
    // One that is another type each time it is made, as decorated ones are.
    Id new_type(Do what, std::initializer_list<u32> operands);
    Id pointer(Storage storage, Id to);
    Id bits(u32 value);                                   // a constant word
    Id real(float value);
    Id yes_or_no(bool value);
    Id null(Id type);
    Id global(Storage storage, Id type, Id initial = {});  // answers a pointer
    Id input(Id type, u32 built_in);
    Id variable(Id type);                                 // of the function, not initialised

    Id op(Do what, Id type, std::initializer_list<u32> operands);
    void run(Do what, std::initializer_list<u32> operands);
    Id math(Math what, Id type, std::initializer_list<u32> operands);

    Id load(Id type, Id from) { return op(Do::Load, type, {from}); }
    void store(Id to, Id value) { run(Do::Store, {to, value}); }

    // What `then` writes is done only where the condition holds.
    template <typename Then>
    void when(const Id condition, Then&& then)
    {
        const Id inside = make_id(), after = make_id();
        run(Do::SelectionMerge, {after, 0});
        run(Do::BranchConditional, {condition, inside, after});
        run(Do::Label, {inside});
        then();
        run(Do::Branch, {after});
        run(Do::Label, {after});
    }
    // `body(i)` for each i below `count`, a word.
    template <typename Body>
    void repeat(const Id count, Body&& body)
    {
        const Id at = variable(word);
        store(at, bits(0));
        const Id head = make_id(), test = make_id(), inside = make_id(), next = make_id(), after = make_id();
        run(Do::Branch, {head});
        run(Do::Label, {head});
        run(Do::LoopMerge, {after, next, 0});
        run(Do::Branch, {test});
        run(Do::Label, {test});
        const Id i = load(word, at);
        run(Do::BranchConditional, {op(Do::ULessThan, truth, {i, count}), inside, after});
        run(Do::Label, {inside});
        body(i);
        run(Do::Branch, {next});
        run(Do::Label, {next});
        store(at, op(Do::IAdd, word, {i, bits(1)}));
        run(Do::Branch, {head});
        run(Do::Label, {after});
    }

    // The whole module, its shader working in groups of so many.
    std::vector<u32> finish(u32 group);
};
} // namespace effects::card
