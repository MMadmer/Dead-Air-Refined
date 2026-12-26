// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "xrEffects/Run/Interpreter.h"
#include "xrEffects/Program/Op.h"

#include "xrCore/Simd/Lanes.h"

namespace simd::XR_LEVEL
{
namespace
{
using effects::Op;
using effects::Work;

XR_LANES I whole(const float* at) { return load(reinterpret_cast<const std::int32_t*>(at)); }
XR_LANES void put(float* at, F v) { store(at, v); }
XR_LANES void put(float* at, I v) { store(reinterpret_cast<std::int32_t*>(at), v); }
#if !XR_AVX2 || XR_AVX512
XR_LANES void put_truth(float* at, M v) { store(at, choose(v, float_of(all(-1)), all(0.f))); }
#else
XR_LANES void put_truth(float* at, M v) { store(at, v); }
#endif
XR_LANES M truth(const float* at) { return less(whole(at), all(0)); }

void run(const Work* works, const std::size_t works_count, float* const* columns, const std::size_t lanes, const float* tables)
{
#define EACH(...)                                         \
    for (std::size_t i = 0; i < lanes; i += LANES)        \
    {                                                     \
        __VA_ARGS__;                                      \
    }                                                     \
    break

    for (const Work* w = works; w != works + works_count; ++w)
    {
        float* const to = columns[w->to];
        const float* const a = columns[w->a];
        const float* const b = columns[w->b];
        const float* const c = columns[w->c];
        switch (Op(w->op))
        {
        case Op::Add: EACH(put(to + i, load(a + i) + load(b + i)));
        case Op::Subtract: EACH(put(to + i, load(a + i) - load(b + i)));
        case Op::Multiply: EACH(put(to + i, load(a + i) * load(b + i)));
        case Op::Divide: EACH(put(to + i, load(a + i) / load(b + i)));
#if XR_AVX2
        case Op::MultiplyAdd: EACH(put(to + i, fused(load(a + i), load(b + i), load(c + i))));
        case Op::MultiplySubtract: EACH(put(to + i, _mm256_fmsub_ps(load(a + i), load(b + i), load(c + i))));
        case Op::SubtractMultiply: EACH(put(to + i, _mm256_fnmadd_ps(load(a + i), load(b + i), load(c + i))));
#else
        case Op::MultiplyAdd: EACH(put(to + i, load(a + i) * load(b + i) + load(c + i)));
        case Op::MultiplySubtract: EACH(put(to + i, load(a + i) * load(b + i) - load(c + i)));
        case Op::SubtractMultiply: EACH(put(to + i, load(c + i) - load(a + i) * load(b + i)));
#endif
        case Op::Smaller: EACH(put(to + i, smaller(load(a + i), load(b + i))));
        case Op::Larger: EACH(put(to + i, larger(load(a + i), load(b + i))));
        case Op::Root: EACH(put(to + i, root(load(a + i))));
        case Op::Floor: EACH(put(to + i, down(load(a + i))));
        case Op::Less: EACH(put_truth(to + i, less(load(a + i), load(b + i))));
        case Op::LessEqual: EACH(put_truth(to + i, less_equal(load(a + i), load(b + i))));
        case Op::Equal: EACH(put_truth(to + i, equal(load(a + i), load(b + i))));
        case Op::IntAdd: EACH(put(to + i, plus(whole(a + i), whole(b + i))));
        case Op::IntSubtract: EACH(put(to + i, minus(whole(a + i), whole(b + i))));
        case Op::IntMultiply: EACH(put(to + i, times(whole(a + i), whole(b + i))));
        case Op::IntSmaller: EACH(put(to + i, smaller(whole(a + i), whole(b + i))));
        case Op::IntLarger: EACH(put(to + i, larger(whole(a + i), whole(b + i))));
        case Op::IntLess: EACH(put_truth(to + i, less(whole(a + i), whole(b + i))));
        case Op::IntEqual: EACH(put_truth(to + i, equal(whole(a + i), whole(b + i))));
        case Op::And: EACH(put(to + i, both(whole(a + i), whole(b + i))));
        case Op::Or: EACH(put(to + i, either(whole(a + i), whole(b + i))));
        case Op::Xor: EACH(put(to + i, differ(whole(a + i), whole(b + i))));
        case Op::Without: EACH(put(to + i, without(whole(a + i), whole(b + i))));
        case Op::ShiftLeft: EACH(put(to + i, left(whole(a + i), w->by)));
        case Op::ShiftRight: EACH(put(to + i, right(whole(a + i), w->by)));
        case Op::ShiftRightSigned: EACH(put(to + i, right_signed(whole(a + i), w->by)));
        case Op::ToInt: EACH(put(to + i, to_int(load(a + i))));
        case Op::ToFloat: EACH(put(to + i, to_float(whole(a + i))));
        case Op::Choose: EACH(put(to + i, choose(truth(a + i), load(b + i), load(c + i))));
        case Op::AsFloat: EACH(put(to + i, load(a + i)));
        case Op::Table: EACH(put(to + i, gather(tables, whole(a + i))));
        default: break;
        }
    }
#undef EACH
}

void fill(float* column, const std::uint32_t bits_of_all, const std::size_t lanes)
{
    const I v = all(bits_of_all);
    for (std::size_t i = 0; i < lanes; i += LANES)
        put(column + i, v);
}

std::uint64_t truths(const float* column, const std::size_t lanes)
{
    std::uint64_t found = 0;
    for (std::size_t i = 0; i < lanes; i += LANES)
        found |= std::uint64_t(bits(truth(column + i))) << i;
    return found;
}
} // namespace

const effects::InterpreterKernels effects_interpreter{run, fill, truths};
} // namespace simd::XR_LEVEL
