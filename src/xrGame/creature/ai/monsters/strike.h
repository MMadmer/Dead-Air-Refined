// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What strikes in a motion of a beast: which ends of its body, at what moment, and how near they come to the body of the
// one it strikes at. The table of blows tells a moment, a distance and a field, and the moment is often not the one the
// clip shows: here the strike is found in the clip itself, once for a motion of a model.
#pragma once

#include "Include/xrRender/animation_motion.h"
#include "xrCore/Tuning.h"
#include "xrCore/xrCore.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <utility>

class CEntityAlive;
class CGameObject;
class IKinematics;
class IKinematicsAnimated;

namespace collide
{
class rq_results;
}

namespace strike
{
constexpr u32 most_ends = 5; // that strike at once

// configs\engine\beast_blows.ltx
struct Measure
{
    float tolerance; // m between what strikes and the body it has struck all the same
    float trunk; // m, half of a person across

    void Read(const Tuning::Section& in)
    {
        in(tolerance, "tolerance");
        in(trunk, "trunk");
    }
};
inline const Tuning::Table<Measure> measure{"engine_beast_blow"};

// A part of a body, as thick everywhere.
struct Limb
{
    Fvector from{}, to{};
    float radius{};
};

// The least way between two segments.
[[nodiscard]] inline float apart(const Fvector& a, const Fvector& to_a, const Fvector& b, const Fvector& to_b)
{
    constexpr float point = 1e-6f; // a segment this short, squared, is one
    const Fvector u = Fvector().sub(to_a, a), v = Fvector().sub(to_b, b), w = Fvector().sub(a, b);
    const float uu = u.dotproduct(u), vv = v.dotproduct(v), uv = u.dotproduct(v);
    const float uw = u.dotproduct(w), vw = v.dotproduct(w);

    // Along the first to where the lines are nearest, across from there to the second, and back when that is past an end.
    const float flat = uu * vv - uv * uv;
    float s = flat > point * uu * vv ? std::clamp((uv * vw - vv * uw) / flat, 0.f, 1.f) : 0.f;
    float t = 0.f;
    if (vv > point)
        t = std::clamp((uv * s + vw) / vv, 0.f, 1.f);
    s = uu > point ? std::clamp((uv * t - uw) / uu, 0.f, 1.f) : 0.f;

    return Fvector().mad(a, u, s).distance_to(Fvector().mad(b, v, t));
}

// How much air is left between a body and an end as thick that went from a place to another; less than nothing: it went in.
[[nodiscard]] inline float gap(const Fvector& from, const Fvector& to, float thickness, std::span<const Limb> body)
{
    float least = flt_max;
    for (const Limb& limb : body)
        least = std::min(least, apart(from, to, limb.from, limb.to) - limb.radius - thickness);
    return least;
}

// The seconds of a clip in which a strike may land.
struct Window
{
    float opens{}, closes{};

    // From which share of the way between two moments of the clip to which it was open; nothing when it was shut all along.
    [[nodiscard]] std::optional<std::pair<float, float>> part(float from, float to) const
    {
        if (to < opens || from > closes || to < from)
            return {};
        const float way = to - from;
        if (way < EPS)
            return std::pair{0.f, 1.f};
        return std::pair{std::clamp((opens - from) / way, 0.f, 1.f), std::clamp((closes - from) / way, 0.f, 1.f)};
    }
};

enum class Verdict : u8
{
    None,
    Hit,
    Miss,
};

// One strike of one playing of a clip. Whatever it meets, it is judged once.
class Swing
{
    bool m_over{};

public:
    [[nodiscard]] bool over() const { return m_over; }

    // The clip has been shown up to a moment.
    Verdict look(const Window& window, float moment, bool touches)
    {
        if (m_over || moment < window.opens)
            return Verdict::None;
        m_over = touches || moment >= window.closes;
        return touches ? Verdict::Hit : m_over ? Verdict::Miss : Verdict::None;
    }

    // The clip is shown no more. A strike that has not been made yet is none.
    Verdict leave(bool made)
    {
        const bool missed = made && !m_over;
        m_over = true;
        return missed ? Verdict::Miss : Verdict::None;
    }
};

// What strikes: a bone that ends a limb, the head or the tail.
struct End
{
    u16 bone{};
    Fvector at{}; // the middle of its shape, about the bone
    float thickness{};
};

// A row of the table of blows, as far as the clip is concerned.
struct Row
{
    MotionID motion;
    float time{}; // a share of the clip
    float until{1.f}; // where the next strike of the clip takes over
    float yaw{}; // the middle of the field, a heading from where the beast looks
    float distance{}; // m between the two

    bool operator==(const Row&) const = default;
};

struct Strike
{
    Row row;
    std::array<End, most_ends> ends{};
    u32 count{}; // none: nothing plain strikes in the clip, and the row is to be taken at its word
    Window window;
    float moment{}; // s of the clip: it is at its fastest
    float share{}; // the same as a share of the clip; of what does not strike plainly, the word of its row
    float reach{}; // m ahead of the beast, the way the field looks
    float low{}; // m over its feet: the lowest an end goes before it while the strike may land

    [[nodiscard]] bool plain() const { return count; }
    [[nodiscard]] std::span<const End> what() const { return {ends.data(), count}; }
    // How far from the beast a person may stand and be touched; and so that the blow is sure to land.
    [[nodiscard]] float touches() const;
    [[nodiscard]] float lands_within() const;
};

// The strikes of the motions of one model, for every creature that has it.
class Book
{
    xr_vector<Strike> m_strikes;
    xr_vector<End> m_ends;

public:
    explicit Book(IKinematics& model);

    [[nodiscard]] std::span<const End> ends() const { return m_ends; }
    // Found in the clip at the first call.
    Strike at(IKinematicsAnimated& model, const Row& row);
};

// It lives as long as somebody holds it. For the thread of the game alone.
[[nodiscard]] std::shared_ptr<Book> book_of(pcstr visual, IKinematics& model);

// For the trace of what creatures do: a blow has been judged.
void put_down(const CGameObject& beast, MotionID motion, float share, float nearest, bool hits);

// The body a strike is to meet, by the pose it was shown in last, from the place it stands at.
class Body
{
    std::array<Limb, 3> m_limbs{};
    u32 m_count{};

public:
    explicit Body(const CEntityAlive& creature);
    operator std::span<const Limb>() const { return {m_limbs.data(), m_count}; }
    // How high over his feet it goes.
    [[nodiscard]] float top() const;
};

// Nothing stands between the middles of the two but what lets a blow through.
[[nodiscard]] bool reaches(const CGameObject& beast, const CEntityAlive& victim, collide::rq_results& found);

// The pose of this frame is wanted at the next one, whether or not somebody looks at the creature.
void ask_pose(const CGameObject& creature);
} // namespace strike
