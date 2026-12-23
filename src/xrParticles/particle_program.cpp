// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "particle_program.h"

namespace particles
{
struct ActionKind
{
    u32 record_size{}; // 0: no such action
    u32 state_size{};
    void (*start)(const std::byte* record, std::byte* state){};
    void (*place)(const std::byte* record, std::byte* state, const Placement& at){};
    void (*play)(const std::byte* record, std::byte* state){};
    void (*stop)(const std::byte* record, std::byte* state){};
    void (*run)(const std::byte* record, std::byte* state, Step& step){};
};

namespace
{
template <typename T>
const T& as(const std::byte* bytes)
{
    return *reinterpret_cast<const T*>(bytes);
}
template <typename T>
T& as(std::byte* bytes)
{
    return *reinterpret_cast<T*>(bytes);
}

template <typename A>
constexpr ActionKind kind_of()
{
    static_assert(std::is_trivially_copyable_v<A> && alignof(A) == 4);
    ActionKind kind;
    kind.record_size = sizeof(A);
    if constexpr (requires { typename A::State; })
    {
        using S = typename A::State;
        static_assert(std::is_trivially_copyable_v<S> && alignof(S) == 4);
        kind.state_size = sizeof(S);
        kind.start = [](const std::byte* record, std::byte* state) { as<S>(state) = as<A>(record).start(); };
        kind.run = [](const std::byte* record, std::byte* state, Step& step) { as<A>(record).run(as<S>(state), step); };
        if constexpr (requires { &A::place; })
            kind.place = [](const std::byte* record, std::byte* state, const Placement& at) {
                as<A>(record).place(as<S>(state), at);
            };
        if constexpr (requires { &A::play; })
            kind.play = [](const std::byte* record, std::byte* state) { as<A>(record).play(as<S>(state)); };
        if constexpr (requires { &A::stop; })
            kind.stop = [](const std::byte* record, std::byte* state) { as<A>(record).stop(as<S>(state)); };
    }
    else
        kind.run = [](const std::byte* record, std::byte*, Step& step) { as<A>(record).run(step); };
    return kind;
}

// By the number an action list names an action with.
constexpr ActionKind action_kinds[] = {
    kind_of<Avoid>(),
    kind_of<Bounce>(),
    {}, // a call of another list: no list the game reads holds one
    kind_of<CopyVertexB>(),
    kind_of<Damping>(),
    kind_of<Explosion>(),
    kind_of<Follow>(),
    kind_of<Gravitate>(),
    kind_of<Gravity>(),
    kind_of<Jet>(),
    kind_of<KillOld>(),
    kind_of<MatchVelocity>(),
    kind_of<Move>(),
    kind_of<OrbitLine>(),
    kind_of<OrbitPoint>(),
    kind_of<RandomAccel>(),
    kind_of<RandomDisplace>(),
    kind_of<RandomVelocity>(),
    kind_of<Restore>(),
    kind_of<Sink>(),
    kind_of<SinkVelocity>(),
    kind_of<Source>(),
    kind_of<SpeedLimit>(),
    kind_of<TargetColor>(),
    kind_of<TargetSize>(),
    kind_of<TargetRotate>(),
    kind_of<TargetRotate>(),
    kind_of<TargetVelocity>(),
    kind_of<TargetVelocity>(),
    kind_of<Vortex>(),
    kind_of<Turbulence>(),
    kind_of<Scatter>(),
};
constexpr u32 target_color = 23;
static_assert(std::size(action_kinds) == 32 && action_kinds[target_color].record_size == sizeof(TargetColor));
} // namespace

bool EffectProgram::load(std::span<const std::byte> list, string256& why)
{
    m_list.assign(list.begin(), list.end());
    m_list_size = list.size();
    m_ops.clear();
    m_state_size = 0;
    if (list.empty())
        return true;

    if (list.size() < sizeof(u32))
    {
        xr_strcpy(why, "holds no action count");
        return false;
    }
    const u32 count = as<u32>(m_list.data());
    size_t at = sizeof(u32);
    for (u32 k = 0; k < count; ++k)
    {
        if (list.size() - at < sizeof(u32))
        {
            xr_sprintf(why, "ends before action %u of %u", k + 1, count);
            return false;
        }
        const u32 type = as<u32>(m_list.data() + at);
        at += sizeof(u32);
        if (type >= std::size(action_kinds) || !action_kinds[type].record_size)
        {
            xr_sprintf(why, "action %u of %u is of no type the game knows (%u)", k + 1, count, type);
            return false;
        }

        const ActionKind& kind = action_kinds[type];
        const size_t left = list.size() - at;
        size_t whole = kind.record_size;
        if (type == target_color)
        {
            // An old list ends before the two times of life, or between them.
            whole -= 2 * sizeof(float);
            for (u32 time = 0; time < 2 && left > whole; ++time)
                whole += sizeof(float);
        }
        if (left < whole)
        {
            xr_sprintf(why, "action %u of %u (type %u) is cut short: %zu of its %zu bytes", k + 1, count, type, left, whole);
            return false;
        }
        if (whole < kind.record_size)
        {
            m_list.resize(at + kind.record_size);
            TargetColor& action = as<TargetColor>(m_list.data() + at);
            if (whole <= offsetof(TargetColor, from))
                action.from = 0.f;
            action.to = 1.f;
        }

        const u32 flags = as<Action>(m_list.data() + at).flags;
        m_ops.push_back({&kind, u32(at), m_state_size, (flags & Action::rotates) != 0});
        m_state_size += kind.state_size;
        at += whole;
    }
    return true;
}

void EffectProgram::start(std::byte* state) const
{
    for (const Op& op : m_ops)
    {
        if (op.kind->start)
            op.kind->start(m_list.data() + op.record, state + op.state);
    }
}

void EffectProgram::place(std::byte* state, const Fmatrix& frame, const Fvector& velocity) const
{
    Fmatrix moved;
    moved.translate(frame.c);
    for (const Op& op : m_ops)
    {
        if (op.kind->place)
            op.kind->place(m_list.data() + op.record, state + op.state, {op.rotates ? frame : moved, velocity});
    }
}

void EffectProgram::play(std::byte* state) const
{
    for (const Op& op : m_ops)
    {
        if (op.kind->play)
            op.kind->play(m_list.data() + op.record, state + op.state);
    }
}

void EffectProgram::stop(std::byte* state) const
{
    for (const Op& op : m_ops)
    {
        if (op.kind->stop)
            op.kind->stop(m_list.data() + op.record, state + op.state);
    }
}

void EffectProgram::run(std::byte* state, Step& step) const
{
    for (const Op& op : m_ops)
        op.kind->run(m_list.data() + op.record, state + op.state, step);
}
} // namespace particles
