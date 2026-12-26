// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The operations of an effect's programs. (The interpreter's kernels include this: it holds no function.)
#pragma once

namespace effects
{
enum class Op : unsigned char
{
    // Leaves.
    Constant,  // `a` is its bits
    Input,     // of the effect's instance; `a` is its slot
    Attribute, // of the particle; `a` is its slot
    Lane,      // the particle's number in its page

    // Of floats.
    Add,
    Subtract,
    Multiply,
    Divide,
    MultiplyAdd,      // a * b + c
    MultiplySubtract, // a * b - c
    SubtractMultiply, // c - a * b
    Smaller,
    Larger,
    Root,
    Floor,
    Less,
    LessEqual,
    Equal,

    // Of whole numbers, 32 bits. And, Or, Xor and Without are of truths as well.
    IntAdd,
    IntSubtract,
    IntMultiply,
    IntSmaller,
    IntLarger,
    IntLess,
    IntEqual,
    And,
    Or,
    Xor,
    Without, // a and not b
    ShiftLeft, // by the constant number in `b`
    ShiftRight,
    ShiftRightSigned,

    ToInt, // toward zero
    ToFloat,
    AsInt, // the same bits
    AsFloat, // likewise; among the steps of a program a copy
    Choose, // a ? b : c
    Table,  // the number `a` of the effect's tables

    // What a video card has of its own; the processor's graph holds them written out.
    Sine, // of the angle
    Cosine,
    Power2,
    Logarithm2,
    ArcTangent2,
    ArcSine,
    ArcCosine,

    // The world is asked: `a` is the first of its arguments in Graph::arguments, `b` how many, `c` the function's
    // number. Its answers are nodes of the kind Answer, `a` the call and `b` which.
    Call,
    Answer,
};
} // namespace effects
