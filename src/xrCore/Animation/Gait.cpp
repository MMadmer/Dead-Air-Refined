// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/Gait.h"

#include "Include/xrRender/animation_blend.h"
#include "xrCore/Animation/SkeletonMotionDefs.hpp"
#include "xrCore/Animation/Springs.h"
#include "xrCore/Threading/TaskManager.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <utility>

namespace gait
{
namespace
{
constexpr float degree = PI / 180.f;
constexpr u32 sole_points = 3; // the tip, the heel and the side
constexpr u32 most_points = most_feet * sole_points;

// configs\engine\motion_steps.ltx. Lengths are shares of the leg, speeds of the pace.
struct RestRules
{
    u32 floor_keys;
    float comes_down, lifts, touches, low_from;
    float comes_share, comes_pace, leaves_share, leaves_pace, agrees_share, agrees_pace;
    float ends_count;
    float slips_way, slips_share, slips_height;

    void Read(const Tuning::Section& in)
    {
        in(floor_keys, "floor_keys", 1);
        in(comes_down, "comes_down");
        in(lifts, "lifts", EPS_L);
        in(touches, "touches");
        in(low_from, "low_from");
        in(comes_share, "comes_share");
        in(comes_pace, "comes_pace");
        in(leaves_share, "leaves_share");
        in(leaves_pace, "leaves_pace");
        in(agrees_share, "agrees_share");
        in(agrees_pace, "agrees_pace");
        in(ends_count, "ends_count");
        in(slips_way, "slips_way");
        in(slips_share, "slips_share");
        in(slips_height, "slips_height");
    }
};
const Tuning::Table<RestRules> g_rest{"engine_motion_steps_rest"};

// Whether the bones go themselves, whether the clip repeats, and who is on his feet at all.
struct ClipRules
{
    float goes, turns, feet_go;
    float even_least, closes_within, closes_steps;
    u32 closes_joints;
    float lies_floor, lies_hips, smoothed;

    void Read(const Tuning::Section& in)
    {
        in(goes, "goes");
        in(turns, "turns");
        turns *= degree;
        in(feet_go, "feet_go");
        in(even_least, "even_least", EPS_L);
        in(closes_within, "closes_within");
        in(closes_steps, "closes_steps");
        in(closes_joints, "closes_joints", 1);
        in(lies_floor, "lies_floor");
        in(lies_hips, "lies_hips");
        in(smoothed, "smoothed", 0.f);
    }
};
const Tuning::Table<ClipRules> g_clip{"engine_motion_steps_clip"};

// How the movement of the body is found by its feet.
struct WayRules
{
    u32 guesses, votes;
    float points_apart, turns_most, turn_counts, as_good;
    u32 rounds, turn_rounds;
    float first_share, first_pace, most_share, most_pace, scatter_pace, turn_doubts, turn_least;
    float stands_pace, back_pace, back_agrees;

    void Read(const Tuning::Section& in)
    {
        in(guesses, "guesses", 1);
        in(votes, "votes", 1);
        in(points_apart, "points_apart", EPS_L);
        in(turns_most, "turns_most");
        in(turn_counts, "turn_counts");
        in(as_good, "as_good");
        in(rounds, "rounds");
        in(turn_rounds, "turn_rounds");
        in(first_share, "first_share");
        in(first_pace, "first_pace", EPS_L);
        in(most_share, "most_share");
        in(most_pace, "most_pace", EPS_L);
        in(scatter_pace, "scatter_pace", EPS_L);
        in(turn_doubts, "turn_doubts");
        in(turn_least, "turn_least");
        turn_least *= degree;
        in(stands_pace, "stands_pace");
        in(back_pace, "back_pace");
        in(back_agrees, "back_agrees");
    }
};
const Tuning::Table<WayRules> g_way{"engine_motion_steps_way"};

// The same span by span, where the speed changes.
struct ChangeRules
{
    u32 least_spans;
    float tried_from, better_by, slips_most;
    float aside_counts_less, votes_enough, gains_pace;
    u32 gains_spans;
    u32 rounds;
    s32 spans_beside;
    float share, pace, turn_arm;
    double least_weight;

    void Read(const Tuning::Section& in)
    {
        in(least_spans, "least_spans");
        in(tried_from, "tried_from");
        in(better_by, "better_by");
        in(slips_most, "slips_most");
        in(aside_counts_less, "aside_counts_less");
        in(votes_enough, "votes_enough", EPS_L);
        in(gains_pace, "gains_pace", EPS_L);
        in(gains_spans, "gains_spans", 1);
        in(rounds, "rounds");
        in(spans_beside, "spans_beside", 0);
        in(share, "share");
        in(pace, "pace", EPS_L);
        in(turn_arm, "turn_arm");
        std::array<double, 1> weight{};
        in(weight, "least_weight", EPS_L, dbl_max);
        least_weight = weight[0];
    }
};
const Tuning::Table<ChangeRules> g_change{"engine_motion_steps_change"};

// Whether the feet can be believed.
struct TrustRules
{
    float ground_least, stands, rolls, slips;
    float flight, flight_spans;
    float each_stands, in_air, in_air_fast;
    float weak_stands;
    u32 weak_of_two, weak_of_more, least_spans;

    void Read(const Tuning::Section& in)
    {
        in(ground_least, "ground_least", EPS_L);
        in(stands, "stands");
        in(rolls, "rolls");
        in(slips, "slips");
        in(flight, "flight");
        in(flight_spans, "flight_spans");
        in(each_stands, "each_stands");
        in(in_air, "in_air");
        in(in_air_fast, "in_air_fast");
        in(weak_stands, "weak_stands");
        in(weak_of_two, "weak_of_two");
        in(weak_of_more, "weak_of_more");
        in(least_spans, "least_spans");
    }
};
const Tuning::Table<TrustRules> g_trust{"engine_motion_steps_trust"};

struct KindRules
{
    float loop_goes, loop_goes_straight, loop_straight, loop_turns;
    float turns, turns_way, turns_pace;
    float stays_pace, stays_pace_near, stays_way;
    float pivot_slow, pivot_fast, pivot_looks;
    u32 end_share, end_spans;
    float end_slow, end_fast;

    void Read(const Tuning::Section& in)
    {
        in(loop_goes, "loop_goes");
        in(loop_goes_straight, "loop_goes_straight");
        in(loop_straight, "loop_straight");
        loop_straight *= degree;
        in(loop_turns, "loop_turns");
        loop_turns *= degree;
        in(turns, "turns");
        turns *= degree;
        in(turns_way, "turns_way");
        in(turns_pace, "turns_pace");
        in(stays_pace, "stays_pace");
        in(stays_pace_near, "stays_pace_near");
        in(stays_way, "stays_way");
        in(pivot_slow, "pivot_slow");
        in(pivot_fast, "pivot_fast");
        in(pivot_looks, "pivot_looks", 0.f);
        in(end_share, "end_share", 1);
        in(end_spans, "end_spans", 1);
        in(end_slow, "end_slow");
        in(end_fast, "end_fast");
    }
};
const Tuning::Table<KindRules> g_kinds{"engine_motion_steps_kinds"};

// Everything is measured by the leg, so a rat and a giant need no numbers of their own.
struct Size
{
    float leg{}; // metres
    float pace{}; // the speed at which bodies of any size go alike, metres a second: 3 of a man

    // Heights over the floor.
    float comes_down() const { return g_rest->comes_down * leg; }
    float lifts() const { return g_rest->lifts * leg; }
    // Times grow with the root of a length.
    float slower() const { return std::sqrt(leg / g_usual_leg->length); }
};

float flat(const Fvector& v) { return std::sqrt(v.x * v.x + v.z * v.z); }

// Turned by an angle from Z to X.
Fvector turned(const Fvector& v, const float angle)
{
    const float sine = std::sin(angle), cosine = std::cos(angle);
    return {v.x * cosine + v.z * sine, v.y, v.z * cosine - v.x * sine};
}

// How a body goes over the ground, in its own space.
struct Going
{
    Fvector way{}; // metres a second
    float turn{}; // radians a second

    // How fast a point that is carried along passes over the ground.
    Fvector over(const Fvector& point) const { return {way.x + turn * point.z, 0.f, way.z - turn * point.x}; }
};

// Where such a body is after this time.
Way gone(const Going& going, const float seconds)
{
    const float angle = going.turn * seconds;
    const bool straight = std::fabs(angle) < 1e-3f;
    const float ahead = straight ? seconds : std::sin(angle) / going.turn;
    const float aside = straight ? 0.5f * angle * seconds : (1.f - std::cos(angle)) / going.turn;
    const Fvector& way = going.way;
    return {{way.x * ahead + way.z * aside, 0.f, way.z * ahead - way.x * aside}, angle, flat(way)};
}

Way joined(const Way& first, const Way& then)
{
    return {Fvector().add(first.place, turned(then.place, first.heading)), first.heading + then.heading, then.speed};
}

// Between two keys that follow each other.
Going between(const Way& from, const Way& to)
{
    const Fvector way = Fvector().sub(to.place, from.place).mul(SAMPLE_FPS);
    return {turned(way, -0.5f * (from.heading + to.heading)), (to.heading - from.heading) * SAMPLE_FPS};
}

float middle_of(xr_vector<float>& values)
{
    const auto middle = values.begin() + values.size() / 2;
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

struct Run
{
    u32 from{}, length{};
};

// The pieces of a clip in which it holds. One over the seam of a loop is one, and none is cut by it.
template <typename Holds>
xr_vector<Run> runs_of(const u32 count, const bool wraps, const Holds& holds)
{
    u32 start = 0;
    if (wraps)
    {
        while (start < count && holds(start))
            ++start;
        if (start == count)
            return {Run{0, count}};
        ++start;
    }
    xr_vector<Run> runs;
    bool before = false;
    for (u32 i = 0; i < count; ++i)
    {
        const u32 at = (start + i) % count;
        const bool now = holds(at);
        if (now && !before)
            runs.push_back({at, 0});
        if (now)
            ++runs.back().length;
        before = now;
    }
    return runs;
}

// What a clip shows of the legs, key by key, in the space of the model.
struct Keys
{
    u32 count{};
    u32 feet{};
    u32 joints{};
    std::array<bool, most_feet> found{};
    xr_vector<Fvector> soles; // of a key the tip, the heel and the side of every foot
    xr_vector<Fvector> places; // of a key every joint of the legs, and the pelvis
    xr_vector<float> hips; // heights, none of a model that names no thighs
    xr_vector<Fmatrix> roots, pelvises;

    u32 points() const { return feet * sole_points; }
    const Fvector& sole(const u32 key, const u32 point) const { return soles[size_t(key) * points() + point]; }
    const Fvector& place(const u32 key, const u32 joint) const { return places[size_t(key) * joints + joint]; }
};

bool is_finite(const Fvector& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// False without a foot, or when the pose is broken.
bool read(const Legs& legs, const u32 bone_count, const u32 frames, const Pose& pose, Keys& keys)
{
    const auto exists = [bone_count](const u16 bone) { return bone != BI_NONE && bone < bone_count; };
    keys.count = frames;
    keys.feet = legs.legs.size();
    xr_vector<u16> joints, thighs;
    for (u32 foot = 0; foot < keys.feet; ++foot)
    {
        const Leg& leg = legs.legs[foot];
        keys.found[foot] = exists(leg.foot);
        if (!keys.found[foot])
            continue;
        for (const u16 bone : {leg.thigh, leg.calf, leg.foot, leg.toe})
            if (exists(bone))
                joints.push_back(bone);
        if (exists(leg.thigh))
            thighs.push_back(leg.thigh);
    }
    if (joints.empty())
        return false;
    if (exists(legs.pelvis))
        joints.push_back(legs.pelvis);
    keys.joints = u32(joints.size());

    xr_vector<Fmatrix> bones(bone_count);
    for (u32 key = 0; key < frames; ++key)
    {
        std::fill(bones.begin(), bones.end(), Fidentity);
        pose(float(key) / SAMPLE_FPS, bones);
        for (u32 foot = 0; foot < keys.feet; ++foot)
        {
            Fvector tip{}, heel{}, side{};
            if (keys.found[foot])
            {
                const Leg& leg = legs.legs[foot];
                bones[exists(leg.toe) ? leg.toe : leg.foot].transform_tiny(tip, leg.tip);
                bones[leg.foot].transform_tiny(heel, leg.heel);
                bones[leg.foot].transform_tiny(side, leg.side);
                if (!is_finite(tip) || !is_finite(heel) || !is_finite(side))
                    return false;
            }
            keys.soles.insert(keys.soles.end(), {tip, heel, side});
        }
        for (const u16 bone : joints)
        {
            if (!is_finite(bones[bone].c))
                return false;
            keys.places.push_back(bones[bone].c);
        }
        if (!thighs.empty())
        {
            float height = 0.f;
            for (const u16 bone : thighs)
                height += bones[bone].c.y;
            keys.hips.push_back(height / float(thighs.size()));
        }
        const Fmatrix& root = exists(legs.root) ? bones[legs.root] : Fidentity;
        const Fmatrix& pelvis = exists(legs.pelvis) ? bones[legs.pelvis] : root;
        for (const Fmatrix* const bone : {&root, &pelvis})
            if (!is_finite(bone->i) || !is_finite(bone->j) || !is_finite(bone->k) || !is_finite(bone->c))
                return false;
        keys.roots.push_back(root);
        keys.pelvises.push_back(pelvis);
    }
    return true;
}

// How far the bone has turned about the vertical, whichever way its own axes lie.
float heading_between(const Fmatrix& from, const Fmatrix& to)
{
    float sine = 0.f, cosine = 0.f;
    for (const auto& [was, is] : {std::pair{&from.i, &to.i}, std::pair{&from.j, &to.j}, std::pair{&from.k, &to.k}})
    {
        sine += was->z * is->x - was->x * is->z;
        cosine += was->x * is->x + was->z * is->z;
    }
    return std::atan2(sine, cosine);
}

// The way of a bone from the first key on.
xr_vector<Way> course_of(const xr_vector<Fmatrix>& bone)
{
    xr_vector<Way> course(bone.size());
    for (size_t key = 1; key < bone.size(); ++key)
    {
        course[key].place = {bone[key].c.x - bone[0].c.x, 0.f, bone[key].c.z - bone[0].c.z};
        const float heading = heading_between(bone[0], bone[key]);
        course[key].heading = heading + PI_MUL_2 * std::round((course[key - 1].heading - heading) / PI_MUL_2);
    }
    return course;
}

// Whether the body goes with the bone: one that only leans while the feet stay is not on its way.
bool travels(const Keys& keys, const xr_vector<Way>& course, const float leg)
{
    const Way& end = course.back();
    if (flat(end.place) <= g_clip->goes * leg && std::fabs(end.heading) <= g_clip->turns)
        return false;
    if (std::fabs(end.heading) > PI)
        return true;
    float moved = 0.f, feet = 0.f;
    for (u32 foot = 0; foot < keys.feet; ++foot)
    {
        if (!keys.found[foot])
            continue;
        Fvector way{};
        for (u32 point = foot * sole_points; point < (foot + 1) * sole_points; ++point)
            way.add(keys.sole(keys.count - 1, point)).sub(keys.sole(0, point));
        moved += flat(way) / float(sole_points);
        feet += 1.f;
    }
    return moved > g_clip->feet_go * leg * feet;
}

// From the way of a bone to that of the model it carries: they part where the body turns and the bone began aside.
void lead_model(xr_vector<Way>& course, const Fvector& bone)
{
    const Fvector began{bone.x, 0.f, bone.z};
    for (Way& way : course)
        way.place.add(began).sub(turned(began, way.heading));
}

// Without the sway of the steps, which stays in the pose. The ends are where they are.
xr_vector<Way> smoothed(const xr_vector<Way>& course, const u32 reach)
{
    xr_vector<Way> smooth(course.size());
    const u32 last = u32(course.size()) - 1;
    for (u32 key = 0; key <= last; ++key)
    {
        const u32 half = std::min({reach, key, last - key});
        Way sum;
        for (u32 beside = key - half; beside <= key + half; ++beside)
        {
            sum.place.add(course[beside].place);
            sum.heading += course[beside].heading;
        }
        const float share = 1.f / float(2 * half + 1);
        smooth[key].place.mul(sum.place, share);
        smooth[key].heading = sum.heading * share;
    }
    return smooth;
}

// The even movement that comes to the same place in the same time.
xr_vector<Way> evened(const xr_vector<Way>& course)
{
    const u32 spans = u32(course.size()) - 1;
    const float seconds = float(spans) / SAMPLE_FPS;
    const Way& end = course.back();
    Going even{{}, end.heading / seconds};
    const Way straight = gone({{0.f, 0.f, 1.f}, even.turn}, seconds);
    const float ahead = straight.place.z, aside = straight.place.x, whole = ahead * ahead + aside * aside;
    if (whole > g_clip->even_least * seconds * seconds)
    {
        even.way = {(end.place.x * ahead - end.place.z * aside) / whole, 0.f,
            (end.place.x * aside + end.place.z * ahead) / whole};
    }
    else // it goes round and comes back: the place it ends at tells nothing of the speed
    {
        for (u32 span = 0; span < spans; ++span)
            even.way.add(between(course[span], course[span + 1]).way);
        even.way.div(float(spans));
    }
    xr_vector<Way> steady(course.size());
    for (u32 key = 0; key <= spans; ++key)
        steady[key] = gone(even, float(key) / SAMPLE_FPS);
    return steady;
}

// Whether the last key runs into the first one: the joints are where they began, but for the way of the body. The ends of many
// clips that were made to go round stand a few keys apart.
bool closes(const Keys& keys, const Way& end, const Fvector& start, const float leg)
{
    const ClipRules& rules = *g_clip;
    const u32 spans = keys.count - 1;
    const Fvector step = Fvector().mul(end.place, 1.f / float(spans));
    xr_vector<float> steps(spans);
    u32 open = 0;
    for (u32 joint = 0; joint < keys.joints; ++joint)
    {
        for (u32 span = 0; span < spans; ++span)
            steps[span] = Fvector().sub(keys.place(span + 1, joint), keys.place(span, joint)).sub(step).magnitude();
        Fvector back = turned(Fvector().sub(keys.place(0, joint), start), end.heading);
        back.add(start).add(end.place);
        if (back.distance_to(keys.place(spans, joint)) > std::max(rules.closes_within * leg, rules.closes_steps * middle_of(steps)))
            ++open;
    }
    return open * rules.closes_joints <= keys.joints;
}

// The floor under each point of the soles, and the lowest of them.
struct Floors
{
    std::array<float, most_points> of{};
    float lowest{flt_max};
};

Floors floors_of(const Keys& keys)
{
    Floors floors;
    xr_vector<float> heights(keys.count);
    for (u32 point = 0; point < keys.points(); ++point)
    {
        if (!keys.found[point / sole_points])
            continue;
        for (u32 key = 0; key < keys.count; ++key)
            heights[key] = keys.sole(key, point).y;
        // A single key that is too low does not move the floor.
        const auto low = heights.begin() + (keys.count - 1) / g_rest->floor_keys;
        std::nth_element(heights.begin(), low, heights.end());
        floors.of[point] = *low;
        floors.lowest = std::min(floors.lowest, *low);
    }
    return floors;
}

// A point of a sole from one key to the next, in the space of the body.
struct Sample
{
    Fvector place{};
    Fvector speed{}; // metres a second
    float above{}; // the floor, metres
    float low{}; // 1 on the floor, 0 where a foot has left it
};

struct Track
{
    Size size;
    u32 feet{};
    u32 points{};
    u32 spans{};
    bool wraps{};
    std::array<bool, most_points> touches{};
    std::array<bool, most_feet> found{};
    xr_vector<Sample> samples;

    float seconds() const { return float(spans) / SAMPLE_FPS; }
    const Sample& at(const u32 span, const u32 point) const { return samples[size_t(span) * points + point]; }
    // Negative past the ends of a clip that does not repeat.
    s32 beside(const u32 span, const s32 by) const
    {
        const s32 at = s32(span) + by, count = s32(spans);
        if (wraps)
            return (at % count + count) % count;
        return at < count ? at : -1;
    }
};

Track track_of(const Keys& keys, const Floors& floors, const Size& size, const bool wraps, const xr_vector<Way>& course)
{
    Track track;
    track.size = size;
    track.feet = keys.feet;
    track.points = keys.points();
    track.spans = keys.count - 1;
    track.wraps = wraps;
    track.found = keys.found;
    for (u32 point = 0; point < track.points; ++point)
        track.touches[point] = keys.found[point / sole_points] && floors.of[point] - floors.lowest <= g_rest->touches * size.leg;

    track.samples.resize(size_t(track.spans) * track.points);
    for (u32 span = 0; span < track.spans; ++span)
    {
        Going going;
        Way body;
        if (!course.empty())
        {
            going = between(course[span], course[span + 1]);
            body.place.lerp(course[span].place, course[span + 1].place, 0.5f);
            body.heading = 0.5f * (course[span].heading + course[span + 1].heading);
        }
        for (u32 point = 0; point < track.points; ++point)
        {
            const Fvector &from = keys.sole(span, point), &to = keys.sole(span + 1, point);
            Sample& sample = track.samples[size_t(span) * track.points + point];
            sample.place = turned(Fvector().lerp(from, to, 0.5f).sub(body.place), -body.heading);
            sample.speed = turned(Fvector().sub(to, from).mul(SAMPLE_FPS), -body.heading);
            sample.speed.y = 0.f;
            if (!course.empty())
                sample.speed.sub(going.over(sample.place));
            sample.above = sample.place.y - floors.of[point];
            sample.low = track.touches[point] ? clampr(1.f - sample.above / size.lifts(), 0.f, 1.f) : 0.f;
        }
    }
    return track;
}

// Over the ground, of a body that goes like this.
Fvector slide(const Sample& sample, const Going& going) { return Fvector().add(sample.speed, going.over(sample.place)); }

bool agrees(const Size& size, const Sample& sample, const Going& going)
{
    const RestRules& rules = *g_rest;
    return flat(slide(sample, going)) < rules.agrees_share * flat(going.over(sample.place)) + rules.agrees_pace * size.pace;
}

// How much of what is low would stand still on the ground.
float agreement(const Track& track, const Going& going, const u32 every = 1)
{
    float sum = 0.f;
    for (u32 span = 0; span < track.spans; span += every)
        for (u32 point = 0; point < track.points; ++point)
            if (const Sample& sample = track.at(span, point); sample.low > 0.f && agrees(track.size, sample, going))
                sum += sample.low;
    return sum;
}

// The movement most of the low samples agree on. What swings past low down goes at many speeds, what stands at one.
Going voted(const Track& track)
{
    struct Guess
    {
        Going going;
        float votes;
    };
    const WayRules& rules = *g_way;
    const float low_from = g_rest->low_from;
    xr_vector<Guess> guesses;
    const u32 every_guess = 1 + track.spans / rules.guesses, every_vote = 1 + track.spans / rules.votes;
    const auto guess = [&](const Going& going, const float share) {
        guesses.push_back({going, share * agreement(track, going, every_vote)});
    };
    // Two points tell a turn as well.
    const float least_apart = _sqr(rules.points_apart * track.size.leg);
    const auto guess_turn = [&](const Sample& one, const Sample& other) {
        const Fvector apart = Fvector().sub(one.place, other.place), parts = Fvector().sub(one.speed, other.speed);
        const float squared = apart.x * apart.x + apart.z * apart.z;
        if (one.low < low_from || other.low < low_from || squared < least_apart)
            return;
        const float turn = (parts.z * apart.x - parts.x * apart.z) / squared;
        if (std::fabs(turn) > rules.turns_most)
            return;
        Fvector way = Fvector().average(one.speed, other.speed);
        way.add(Going{{}, turn}.over(Fvector().average(one.place, other.place))).invert();
        guess({way, turn}, rules.turn_counts);
    };

    Fvector mean{};
    float weight = 0.f;
    for (const Sample& sample : track.samples)
    {
        mean.mad(sample.speed, sample.low);
        weight += sample.low;
    }
    if (weight <= 0.f)
        return {};
    mean.div(-weight);

    for (u32 span = 0; span < track.spans; span += every_guess)
    {
        for (u32 foot = 0; foot < track.feet; ++foot)
        {
            const Sample* const sole = &track.at(span, foot * sole_points);
            for (u32 point = 0; point < sole_points; ++point)
                if (sole[point].low >= low_from)
                    guess({Fvector().invert(sole[point].speed), 0.f}, 1.f);
            guess_turn(sole[0], sole[1]);
            guess_turn(sole[0], sole[2]);
            guess_turn(sole[1], sole[2]);
            if (foot + 1 < track.feet)
                guess_turn(sole[0], sole[sole_points]);
        }
    }
    if (guesses.empty())
        return {};
    const float most = std::ranges::max_element(guesses, {}, &Guess::votes)->votes;
    // Of those that are as good, the one nearest to the mean of what is low.
    const Guess* best = nullptr;
    float nearest = flt_max;
    for (const Guess& one : guesses)
    {
        const float off = flat(Fvector().sub(one.going.way, mean));
        if (one.votes >= rules.as_good * most && off < nearest)
        {
            best = &one;
            nearest = off;
        }
    }
    return best ? best->going : Going{};
}

// The weighted least squares of a ground that moves as one under the samples.
class Sums
{
public:
    void add(const Sample& sample, const double weight)
    {
        const double px = sample.place.x, pz = sample.place.z, vx = sample.speed.x, vz = sample.speed.z;
        m_weight += weight;
        m_px += weight * px;
        m_pz += weight * pz;
        m_vx += weight * vx;
        m_vz += weight * vz;
        m_lever += weight * (px * px + pz * pz);
        m_moment += weight * (vz * px - vx * pz);
    }

    double weight() const { return m_weight; }
    // Metres squared: how far apart the samples lie, by which a turn is told from a movement.
    double lever() const { return std::max(m_lever - (m_px * m_px + m_pz * m_pz) / m_weight, 0.0); }
    float turn(const double hold = 0.0, const double toward = 0.0) const
    {
        const double spread = lever() + hold;
        const double moment = m_moment - (m_vz * m_px - m_vx * m_pz) / m_weight;
        return spread > 1e-9 ? float((moment + hold * toward) / spread) : 0.f;
    }
    Going going(const float turn) const
    {
        const Fvector place{float(m_px / m_weight), 0.f, float(m_pz / m_weight)};
        Fvector way = Going{{}, turn}.over(place);
        way.add({float(m_vx / m_weight), 0.f, float(m_vz / m_weight)}).invert();
        return {way, turn};
    }

private:
    double m_weight{}, m_px{}, m_pz{}, m_vx{}, m_vz{}, m_lever{}, m_moment{};
};

// Less for what is farther off, nothing from `reach` on.
float nearness(const float off, const float reach) { return off < reach ? _sqr(1.f - _sqr(off / reach)) : 0.f; }

// The guess made exact. A turn that cannot be told from the scatter of the samples is none.
Going fitted(const Track& track, Going going, const xr_vector<float>& weights)
{
    const WayRules& rules = *g_way;
    const float pace = track.size.pace;
    xr_vector<float> misses;
    bool turns = true;
    float reach = rules.first_share * flat(going.way) + rules.first_pace * pace;
    for (u32 round = 0; round < rules.rounds; ++round)
    {
        misses.clear();
        for (size_t i = 0; i < weights.size(); ++i)
        {
            if (weights[i] <= 0.f)
                continue;
            if (const float miss = flat(slide(track.samples[i], going)); miss < reach)
                misses.push_back(miss);
        }
        if (misses.size() < 3)
            return going;
        // (The deviation of a normal scatter by its median, and where Tukey's weight of it ends.)
        const float scatter = std::max(1.48f * middle_of(misses), rules.scatter_pace * pace);
        reach = std::min(4.7f * scatter, rules.most_share * flat(going.way) + rules.most_pace * pace);

        Sums sums;
        for (size_t i = 0; i < weights.size(); ++i)
            if (weights[i] > 0.f)
                if (const float counts = nearness(flat(slide(track.samples[i], going)), reach); counts > 0.f)
                    sums.add(track.samples[i], weights[i] * counts);
        if (sums.weight() <= 1e-6)
            return going;
        going = sums.going(turns ? sums.turn() : 0.f);
        if (round + 1 == rules.turn_rounds)
        {
            const float doubt = scatter / float(std::sqrt(std::max(sums.lever(), 1e-9)));
            if (std::fabs(going.turn) > rules.turn_doubts * doubt && std::fabs(going.turn) * track.seconds() > rules.turn_least)
                return going;
            turns = false;
            going = sums.going(0.f);
        }
    }
    return going;
}

// What the feet do on a ground the body goes over like this.
struct Reading
{
    xr_vector<Going> goings; // of every span
    xr_vector<u8> held; // of every sample: the point rests on the ground
    xr_vector<u8> stands; // of every span and foot
    float slip{}; // of the points that rest, a share of the speed of the ground
    bool good{};
};

float slide_at(const Track& track, const Reading& reading, const u32 span, const u32 point)
{
    return flat(slide(track.at(span, point), reading.goings[span]));
}

// Stands which a foot parts by slipping a little are one.
void join_slips(const Track& track, const Reading& reading, const u32 foot, xr_vector<u8>& on)
{
    struct Step
    {
        Run air;
        float length, height;
    };
    xr_vector<Step> steps;
    float farthest = 0.f;
    for (const Run& air : runs_of(track.spans, track.wraps, [&on](const u32 span) { return !on[span]; }))
    {
        if (air.length == track.spans)
            return;
        if (!track.wraps && (!air.from || air.from + air.length == track.spans))
            continue;
        Fvector way{};
        float high = 0.f;
        for (u32 i = 0; i < air.length; ++i)
        {
            const u32 span = (air.from + i) % track.spans;
            float lowest = flt_max;
            for (u32 point = foot * sole_points; point < (foot + 1) * sole_points; ++point)
            {
                const Sample& sample = track.at(span, point);
                way.mad(slide(sample, reading.goings[span]), SAMPLE_SPF / float(sole_points));
                if (track.touches[point])
                    lowest = std::min(lowest, sample.above);
            }
            high = std::max(high, lowest);
        }
        steps.push_back({air, flat(way), high});
        farthest = std::max(farthest, steps.back().length);
    }
    const RestRules& rules = *g_rest;
    const float least = std::max(rules.slips_way * track.size.leg, track.wraps ? rules.slips_share * farthest : 0.f);
    for (const Step& step : steps)
        if (step.length < least && step.height < rules.slips_height * track.size.leg)
            for (u32 i = 0; i < step.air.length; ++i)
                on[(step.air.from + i) % track.spans] = 1;
}

// Finds what rests. It has to come nearer to rest than it then may leave it: a contact does not flicker at the limit.
void hold(const Track& track, Reading& reading)
{
    const RestRules& rules = *g_rest;
    const Size& size = track.size;
    const u32 spans = track.spans;
    reading.held.assign(track.samples.size(), 0);
    reading.stands.assign(size_t(spans) * track.feet, 0);
    xr_vector<u8> on(spans);
    const auto close_gaps = [&] {
        for (const Run& gap : runs_of(spans, track.wraps, [&on](const u32 span) { return !on[span]; }))
            if (gap.length == 1 && spans > 2 && (track.wraps || (gap.from && gap.from + 1 < spans)))
                on[gap.from] = 1;
    };
    for (u32 point = 0; point < track.points; ++point)
    {
        if (!track.touches[point])
            continue;
        bool rests = false;
        // A loop is gone through twice: the first time tells how it begins.
        for (u32 turn = track.wraps ? 0 : 1; turn < 2; ++turn)
        {
            for (u32 span = 0; span < spans; ++span)
            {
                const Sample& sample = track.at(span, point);
                const float ground = flat(reading.goings[span].over(sample.place));
                const float off = slide_at(track, reading, span, point);
                rests = rests ?
                    sample.above < size.lifts() && off < rules.leaves_share * ground + rules.leaves_pace * size.pace :
                    sample.above < size.comes_down() && off < rules.comes_share * ground + rules.comes_pace * size.pace;
                on[span] = rests;
            }
        }
        close_gaps();
        if (spans > 2)
        {
            for (const Run& run : runs_of(spans, track.wraps, [&on](const u32 span) { return on[span] != 0; }))
                if (run.length == 1)
                    on[run.from] = 0;
        }
        for (u32 span = 0; span < spans; ++span)
            reading.held[size_t(span) * track.points + point] = on[span];
    }
    for (u32 foot = 0; foot < track.feet; ++foot)
    {
        for (u32 span = 0; span < spans; ++span)
        {
            const u8* const sole = &reading.held[size_t(span) * track.points + foot * sole_points];
            on[span] = sole[0] || sole[1] || sole[2];
        }
        close_gaps();
        join_slips(track, reading, foot, on);
        for (u32 span = 0; span < spans; ++span)
            reading.stands[size_t(span) * track.feet + foot] = on[span];
    }
}

// Of a sample by its rest: the ends of a contact count less, a part of them is in the air.
float weight_of(const Track& track, const Reading& reading, const u32 span, const u32 point)
{
    const auto rests = [&](const s32 at) { return at < 0 || reading.held[size_t(at) * track.points + point]; };
    if (!rests(s32(span)))
        return 0.f;
    return rests(track.beside(span, -1)) && rests(track.beside(span, 1)) ? 1.f : g_rest->ends_count;
}

// Whether the feet can be believed.
void judge(const Track& track, Reading& reading)
{
    const TrustRules& rules = *g_trust;
    const float pace = track.size.pace;
    double weight = 0.0, slips = 0.0, grounds = 0.0;
    std::array<Fvector, most_feet> drifts{};
    std::array<float, most_feet> rested{};
    for (u32 span = 0; span < track.spans; ++span)
    {
        for (u32 point = 0; point < track.points; ++point)
        {
            const float counts = weight_of(track, reading, span, point);
            if (counts <= 0.f)
                continue;
            const Sample& sample = track.at(span, point);
            const Fvector slip = slide(sample, reading.goings[span]);
            weight += counts;
            slips += counts * _sqr(flat(slip));
            grounds += counts * _sqr(flat(reading.goings[span].over(sample.place)));
            drifts[point / sole_points].mad(slip, counts);
            rested[point / sole_points] += counts;
        }
    }
    if (weight <= 0.0)
        return;
    const float ground = std::max(float(std::sqrt(grounds / weight)), rules.ground_least * pace);
    reading.slip = float(std::sqrt(slips / weight)) / ground;

    float speed = 0.f;
    for (const Going& going : reading.goings)
        speed += flat(going.way) / float(track.spans);
    u32 in_air = 0, longest = 0;
    const auto nothing_stands = [&](const u32 span) {
        const u8* const feet = &reading.stands[size_t(span) * track.feet];
        return std::none_of(feet, feet + track.feet, [](const u8 stands) { return stands != 0; });
    };
    for (const Run& air : runs_of(track.spans, track.wraps, nothing_stands))
    {
        in_air += air.length;
        longest = std::max(longest, air.length);
    }
    // What does not go round and flies longer than any step is a jump.
    const float longest_flight = rules.flight * track.size.slower() * SAMPLE_FPS;
    const bool jumps = !track.wraps && float(longest) > std::max(longest_flight, rules.flight_spans);
    // Under a body that goes a foot rolls and settles as fast in a slow gait as in a quick one.
    const float rolls = speed < rules.stands * pace ? 0.f : rules.rolls * pace;
    if (reading.slip * ground > rules.slips * ground + rolls)
        return;
    std::array<u32, most_feet> stands{};
    for (u32 span = 0; span < track.spans; ++span)
    {
        for (u32 foot = 0; foot < track.feet; ++foot)
            stands[foot] += reading.stands[size_t(span) * track.feet + foot];
    }
    // A beast that hops along may be carried by its hands between the steps: its feet are heard if each stands long enough.
    bool stand_long = true;
    for (u32 foot = 0; foot < track.feet; ++foot)
        stand_long = stand_long && (!track.found[foot] || float(stands[foot]) >= rules.each_stands * float(track.spans));
    if (!stand_long && (jumps || float(in_air) > (speed > pace ? rules.in_air_fast : rules.in_air) * float(track.spans)))
        return;
    if (speed < rules.stands * pace)
    {
        reading.good = true;
        return;
    }

    u32 weak = 0, feet = 0;
    for (u32 foot = 0; foot < track.feet; ++foot)
    {
        if (!track.found[foot])
            continue;
        ++feet;
        if (float(stands[foot]) < rules.weak_stands * float(track.spans))
            ++weak;
        if (rested[foot] > 0.f)
            drifts[foot].div(rested[foot]);
        for (u32 other = 0; other < foot; ++other)
        {
            if (rested[foot] > 0.f && rested[other] > 0.f &&
                flat(Fvector().sub(drifts[foot], drifts[other])) > rules.slips * ground + rolls)
                return;
        }
    }
    // Of four feet two are enough: many a beast was made with some that never come down.
    reading.good = track.spans >= rules.least_spans && weak * (feet > 2 ? rules.weak_of_more : rules.weak_of_two) <= feet;
}

// The feet of a body that goes evenly.
Reading read_even(const Track& track)
{
    const WayRules& rules = *g_way;
    Reading reading;
    xr_vector<float> weights(track.samples.size());
    std::ranges::transform(track.samples, weights.begin(), &Sample::low);
    Going going = fitted(track, voted(track), weights);
    const auto rest = [&] {
        if (going.turn == 0.f && flat(going.way) < rules.stands_pace * track.size.pace)
            going = {};
        reading.goings.assign(track.spans, going);
        hold(track, reading);
    };
    rest();
    // Once more by what was found to rest.
    for (u32 span = 0; span < track.spans; ++span)
        for (u32 point = 0; point < track.points; ++point)
            weights[size_t(span) * track.points + point] = weight_of(track, reading, span, point);
    going = fitted(track, going, weights);
    rest();
    judge(track, reading);
    // Feet that go back and forth alike do not tell which of the two is the way.
    if (reading.good && flat(going.way) > rules.back_pace * track.size.pace)
    {
        const Going other{Fvector().invert(going.way), going.turn};
        reading.good = agreement(track, other) < rules.back_agrees * agreement(track, going);
    }
    return reading;
}

// Span by span, for a body that sets off, stops or turns back. It is followed from where the feet tell most, so what swings
// does not mislead: no body changes its speed at once.
xr_vector<Going> followed(const Track& track, const float turn)
{
    const ChangeRules& rules = *g_change;
    const float pace = track.size.pace, low_from = g_rest->low_from;
    const u32 spans = track.spans;
    struct Found
    {
        Fvector way{};
        float votes{};
    };
    const auto look = [&](const u32 span, const Fvector* const from, const float room) {
        svector<const Sample*, 3 * most_points> low;
        for (s32 by = -1; by <= 1; ++by)
        {
            const s32 at = track.beside(span, by);
            for (u32 point = 0; at >= 0 && point < track.points; ++point)
                if (const Sample& sample = track.at(u32(at), point); sample.low > 0.f)
                    low.push_back(&sample);
        }
        Found best;
        for (const Sample* const one : low)
        {
            if (one->low < low_from)
                continue;
            const Going going{slide(*one, {{}, turn}).invert(), turn};
            float likely = 1.f;
            if (from)
            {
                const float off = flat(Fvector().sub(going.way, *from));
                if (off > room)
                    continue;
                likely = 1.f - rules.aside_counts_less * off / room;
            }
            float votes = 0.f;
            for (const Sample* const voter : low)
                if (agrees(track.size, *voter, going))
                    votes += voter->low;
            if (votes * likely > best.votes)
                best = {going.way, votes * likely};
        }
        return best;
    };

    xr_vector<Found> found(spans);
    u32 surest = 0;
    Found most;
    for (u32 span = 0; span < spans; ++span)
        if (const Found here = look(span, nullptr, 0.f); here.votes > most.votes)
        {
            most = here;
            surest = span;
        }
    if (most.votes < rules.votes_enough)
        return {};
    found[surest] = most;
    const auto follow = [&](const s32 step, const u32 count) {
        Fvector last = most.way;
        u32 since = 1;
        for (u32 i = 1; i <= count; ++i)
        {
            const u32 span = u32(track.beside(surest, step * s32(i)));
            const Found here = look(span, &last, rules.gains_pace * pace * float(std::min(since, rules.gains_spans)));
            if (here.votes < rules.votes_enough)
            {
                ++since;
                continue;
            }
            found[span] = here;
            last = here.way;
            since = 1;
        }
    };
    follow(1, spans - 1 - (track.wraps ? 0 : surest));
    if (!track.wraps)
        follow(-1, surest);

    // Made exact by what lies about each span.
    xr_vector<Going> goings(spans);
    xr_vector<u8> sure(spans);
    for (u32 span = 0; span < spans; ++span)
    {
        if (found[span].votes <= 0.f)
            continue;
        Going going{found[span].way, turn};
        for (u32 round = 0; round < rules.rounds; ++round)
        {
            const float reach = rules.share * flat(going.way) + rules.pace * pace;
            Sums sums;
            for (s32 by = -rules.spans_beside; by <= rules.spans_beside; ++by)
            {
                const s32 at = track.beside(span, by);
                for (u32 point = 0; at >= 0 && point < track.points; ++point)
                {
                    const Sample& sample = track.at(u32(at), point);
                    const float counts = nearness(flat(slide(sample, going)), reach);
                    if (sample.low > 0.f && counts > 0.f)
                        sums.add(sample, sample.low * counts * (1.f - float(std::abs(by)) / float(rules.spans_beside + 1)));
                }
            }
            if (sums.weight() < rules.least_weight)
                break;
            going = sums.going(sums.turn(sums.weight() * _sqr(rules.turn_arm * track.size.leg), turn));
        }
        goings[span] = going;
        sure[span] = 1;
    }
    for (const Run& gap : runs_of(spans, track.wraps, [&sure](const u32 span) { return !sure[span]; }))
    {
        const s32 before = track.beside(gap.from, -1), after = track.beside(gap.from, s32(gap.length));
        for (u32 i = 0; i < gap.length; ++i)
        {
            const float share = before < 0 ? 1.f : after < 0 ? 0.f : float(i + 1) / float(gap.length + 1);
            const Going &from = goings[before < 0 ? after : before], &to = goings[after < 0 ? before : after];
            Going& here = goings[(gap.from + i) % spans];
            here.way.lerp(from.way, to.way, share);
            here.turn = from.turn + (to.turn - from.turn) * share;
        }
    }
    float whole_turn = 0.f;
    for (const Going& going : goings)
        whole_turn += going.turn * SAMPLE_SPF;
    for (u32 pass = 0; pass < 2; ++pass)
    {
        const xr_vector<Going> rough = goings;
        for (u32 span = 0; span < spans; ++span)
        {
            const s32 before = track.beside(span, -1), after = track.beside(span, 1);
            const Going &from = rough[before < 0 ? span : u32(before)], &to = rough[after < 0 ? span : u32(after)];
            goings[span].way = Fvector().add(from.way, to.way).mul(0.25f).mad(rough[span].way, 0.5f);
            goings[span].turn =
                std::fabs(whole_turn) > g_way->turn_least ? 0.25f * (from.turn + to.turn) + 0.5f * rough[span].turn : 0.f;
        }
    }
    return goings;
}

// The part of the next span the foot still rests in: for the rest of it, it slides as in the one beyond.
float still_part(const Track& track, const Reading& reading, const u32 foot, const u32 span, const s32 step)
{
    const s32 next = track.beside(span, step), beyond = track.beside(span, 2 * step);
    if (next < 0 || beyond < 0)
        return 0.f;
    float part = 0.f;
    for (u32 point = foot * sole_points; point < (foot + 1) * sole_points; ++point)
    {
        if (!reading.held[size_t(span) * track.points + point] || track.at(u32(next), point).above >= track.size.lifts())
            continue;
        const float slow = slide_at(track, reading, u32(next), point), fast = slide_at(track, reading, u32(beyond), point);
        if (slow < fast)
            part = std::max(part, 1.f - slow / fast);
    }
    return part;
}

Foot foot_of(const Track& track, const Reading& reading, const u32 foot)
{
    Foot made;
    const float whole = float(track.spans);
    const auto stands = [&](const u32 span) { return reading.stands[size_t(span) * track.feet + foot] != 0; };
    for (const Run& run : runs_of(track.spans, track.wraps, stands))
    {
        const u32 behind = run.from + run.length;
        const bool always = run.length == track.spans;
        const bool lands = !always && (track.wraps || run.from), lifts = !always && (track.wraps || behind < track.spans);
        float begins = float(run.from), ends = float(behind);
        if (lands)
            begins -= still_part(track, reading, foot, run.from, -1);
        if (lifts)
            ends += still_part(track, reading, foot, (behind - 1) % track.spans, 1);
        if (begins < 0.f)
        {
            begins += whole;
            ends += whole;
        }
        if (begins >= whole)
        {
            begins -= whole;
            ends -= whole;
        }
        if (lands)
            made.strikes.push_back(begins / SAMPLE_FPS);
        made.stands.push_back({begins / SAMPLE_FPS, std::min(ends, whole) / SAMPLE_FPS});
        if (ends > whole)
            made.stands.push_back({0.f, (ends - whole) / SAMPLE_FPS});
    }
    std::ranges::sort(made.stands, {}, &Contact::begins);
    std::ranges::sort(made.strikes);
    return made;
}

xr_vector<Way> course_along(const xr_vector<Going>& goings)
{
    xr_vector<Way> course(goings.size() + 1);
    for (size_t span = 0; span < goings.size(); ++span)
        course[span + 1] = joined(course[span], gone(goings[span], SAMPLE_SPF));
    return course;
}

Kind kind_of(const Track& track, const xr_vector<Way>& course, const xr_vector<Going>& goings, const Fvector& mean)
{
    const KindRules& rules = *g_kinds;
    const Size& size = track.size;
    const u32 spans = track.spans;
    const float turn = std::fabs(course.back().heading);
    if (track.wraps)
    {
        const float speed = flat(mean);
        if (speed >= rules.loop_goes * size.pace ||
            (speed >= rules.loop_goes_straight * size.pace && turn < rules.loop_straight))
            return Kind::Loop;
        return turn >= rules.loop_turns ? Kind::Turn : Kind::Idle;
    }

    xr_vector<float> speeds(spans);
    std::ranges::transform(goings, speeds.begin(), [](const Going& going) { return flat(going.way); });
    const float fastest = *std::ranges::max_element(speeds), gone_off = flat(course.back().place);
    if (turn >= rules.turns && gone_off < rules.turns_way * size.leg && fastest < rules.turns_pace * size.pace)
        return Kind::Turn;
    if (fastest < rules.stays_pace * size.pace ||
        (fastest < rules.stays_pace_near * size.pace && gone_off < rules.stays_way * size.leg))
        return turn >= rules.loop_turns ? Kind::Turn : Kind::Idle;

    // Where it is slowest between two pieces that are fast.
    float before = 0.f, slowest = rules.pivot_slow * fastest;
    u32 pivot = spans;
    for (u32 span = 0; span < spans; ++span)
    {
        before = std::max(before, speeds[span]);
        if (before > rules.pivot_fast * fastest && speeds[span] < slowest &&
            *std::max_element(speeds.begin() + span, speeds.end()) > rules.pivot_fast * fastest)
        {
            slowest = speeds[span];
            pivot = span;
        }
    }
    if (pivot < spans)
    {
        const u32 reach = u32(rules.pivot_looks * SAMPLE_FPS);
        const Fvector came = Fvector().sub(course[pivot].place, course[pivot - std::min(pivot, reach)].place);
        const Fvector goes = Fvector().sub(course[std::min(pivot + 1 + reach, spans)].place, course[pivot + 1].place);
        if (came.dotproduct(goes) < 0.f)
            return Kind::Pivot;
    }

    const u32 edge = std::min(std::max(spans / rules.end_share, rules.end_spans), spans);
    const auto mean_of = [edge](const auto first) {
        float sum = 0.f;
        for (u32 i = 0; i < edge; ++i)
            sum += first[i];
        return sum / float(edge);
    };
    const float begins = mean_of(speeds.begin()), ends = mean_of(speeds.end() - edge);
    if (begins < rules.end_slow * fastest && ends > rules.end_fast * fastest)
        return Kind::Start;
    if (begins > rules.end_fast * fastest && ends < rules.end_slow * fastest)
        return Kind::Stop;
    return Kind::Other;
}

// Of the clip, whatever is asked for.
float moment(const Gait& gait, const float seconds)
{
    if (!std::isfinite(seconds) || gait.seconds <= 0.f)
        return 0.f;
    if (!gait.loops)
        return clampr(seconds, 0.f, gait.seconds);
    float in_loop = std::fmod(seconds, gait.seconds);
    if (in_loop < 0.f)
        in_loop += gait.seconds;
    return in_loop < gait.seconds ? in_loop : 0.f;
}

// Where a step of the first foot begins and how long it is, about this moment. Of a clip that does not repeat the first and
// the last of its steps go on beyond it.
bool step_about(const Gait& gait, const float seconds, float& begins, float& lasts)
{
    if (gait.feet.empty())
        return false;
    const xr_vector<float>& strikes = gait.feet[0].strikes;
    if (strikes.size() < (gait.loops ? 1u : 2u))
        return false;
    const size_t behind = size_t(std::ranges::upper_bound(strikes, seconds) - strikes.begin());
    if (gait.loops)
    {
        begins = behind ? strikes[behind - 1] : strikes.back() - gait.seconds;
        lasts = (behind < strikes.size() ? strikes[behind] : strikes.front() + gait.seconds) - begins;
    }
    else
    {
        const size_t step = std::min(behind ? behind - 1 : 0, strikes.size() - 2);
        begins = strikes[step];
        lasts = strikes[step + 1] - begins;
    }
    return lasts > 0.f;
}
} // namespace

Way Gait::way_at(const float when) const
{
    if (!std::isfinite(when) || when <= 0.f || seconds <= 0.f)
        return way.empty() ? Way{{}, 0.f, speed()} : way.front();
    const float into = loops ? when : std::min(when, seconds);
    if (way.size() < 2)
        return gone({velocity, spin}, into);

    // Every turn of a loop begins where the last one ended: as many as there were, by twos, fours and so on.
    const u32 turns = loops ? u32(std::min(into / seconds, 1e6f)) : 0;
    Way begun, turned_round = way.back();
    for (u32 rest = turns; rest; rest >>= 1)
    {
        if (rest & 1)
            begun = joined(begun, turned_round);
        turned_round = joined(turned_round, turned_round);
    }
    const float key = clampr(into - float(turns) * seconds, 0.f, seconds) * SAMPLE_FPS;
    const size_t from = std::min(size_t(key), way.size() - 2);
    const float share = std::min(key - float(from), 1.f);
    const Way &one = way[from], &next = way[from + 1];
    return joined(begun, {Fvector().lerp(one.place, next.place, share), one.heading + (next.heading - one.heading) * share,
        one.speed + (next.speed - one.speed) * share});
}

Fvector Gait::velocity_at(const float when) const
{
    if (way.size() < 2)
        return velocity;
    const s32 spans = s32(way.size()) - 1;
    const float middle = moment(*this, when) * SAMPLE_FPS - 0.5f, whole = std::floor(middle);
    const auto of = [&](const s32 span) {
        const s32 at = loops ? (span + spans) % spans : clampr(span, 0, spans - 1);
        return between(way[at], way[at + 1]).way;
    };
    return Fvector().lerp(of(s32(whole)), of(s32(whole) + 1), middle - whole);
}

bool Gait::stands(const u32 foot, const float when) const
{
    if (foot >= feet.size())
        return false;
    const float at = moment(*this, when);
    return std::ranges::any_of(
        feet[foot].stands, [at](const Contact& contact) { return contact.begins <= at && at <= contact.ends; });
}

float Gait::lands_in(const u32 foot, const float when) const
{
    if (foot >= feet.size() || feet[foot].strikes.empty())
        return -1.f;
    const xr_vector<float>& strikes = feet[foot].strikes;
    const float at = moment(*this, when);
    if (const auto next = std::ranges::upper_bound(strikes, at); next != strikes.end())
        return *next - at;
    return loops ? strikes.front() + seconds - at : -1.f;
}

float Gait::phase_at(const float when) const
{
    const float at = moment(*this, when);
    float begins{}, lasts{};
    if (!step_about(*this, at, begins, lasts))
        return -1.f;
    const float steps = (at - begins) / lasts, phase = steps - std::floor(steps);
    return phase < 1.f ? phase : 0.f;
}

float Gait::moment_of(const float phase) const
{
    float begins{}, lasts{};
    if (!std::isfinite(phase) || feet.empty() || feet[0].strikes.empty() ||
        !step_about(*this, feet[0].strikes.front(), begins, lasts))
        return 0.f;
    return moment(*this, begins + (phase - std::floor(phase)) * lasts);
}

Gait measure(const Legs& legs, const u32 bone_count, const Clip& clip, const Pose& pose)
{
    Gait made;
    made.feet.resize(legs.legs.size());
    if (!clip.frames)
        return made;
    const u32 spans = clip.frames - 1;
    made.seconds = float(spans) / SAMPLE_FPS;

    Keys keys;
    if (!pose || !read(legs, bone_count, clip.frames, pose, keys))
        return made;
    const Floors floors = floors_of(keys);
    const float hips = keys.hips.empty() ? 0.f : middle_of(keys.hips) - floors.lowest;
    Size size{legs.length > 0.f ? legs.length : hips};
    if (!(size.leg > 0.01f) || !std::isfinite(size.leg))
        return made;
    size.pace = std::sqrt(9.81f * size.leg);
    const ClipRules& rules = *g_clip;
    // Who lies, sits on the ground or hangs over it does not stand on his feet, however still they are.
    if (floors.lowest > rules.lies_floor * size.leg || (!keys.hips.empty() && hips < rules.lies_hips * size.leg))
        return made;

    if (!spans)
    {
        for (u32 foot = 0; foot < keys.feet; ++foot)
        {
            const float* const sole = &floors.of[foot * sole_points];
            if (keys.found[foot] && std::min({sole[0], sole[1], sole[2]}) - floors.lowest < size.comes_down())
                made.feet[foot].stands.push_back({});
        }
        made.kind = Kind::Idle;
        return made;
    }

    // The way of the body: that of the root, or of the pelvis over a root that stays.
    xr_vector<Way> course = course_of(keys.roots);
    Fvector began = keys.roots.front().c;
    made.travels = travels(keys, course, size.leg);
    if (!made.travels)
    {
        course = course_of(keys.pelvises);
        began = keys.pelvises.front().c;
        made.travels = travels(keys, course, size.leg);
    }
    made.loops = !clip.stops_at_end && closes(keys, made.travels ? course.back() : Way{}, began, size.leg);
    if (!made.travels)
        course.clear();
    else if (made.loops)
    {
        lead_model(course, began);
        course = evened(course);
    }
    else
    {
        course = smoothed(course, u32(rules.smoothed * size.slower() * SAMPLE_FPS + 0.5f));
        lead_model(course, began);
    }

    const Track track = track_of(keys, floors, size, made.loops, course);
    Reading reading;
    bool changes = false;
    if (made.travels)
    {
        reading.goings.resize(spans);
        for (u32 span = 0; span < spans; ++span)
            reading.goings[span] = between(course[span], course[span + 1]);
        hold(track, reading);
        judge(track, reading);
    }
    else
    {
        const ChangeRules& change = *g_change;
        reading = read_even(track);
        if (spans >= change.least_spans && (reading.good ? reading.slip > change.tried_from : !made.loops))
        {
            Reading other;
            other.goings = followed(track, reading.good ? reading.goings.front().turn : 0.f);
            if (!other.goings.empty())
            {
                hold(track, other);
                judge(track, other);
            }
            if (other.good && other.slip < (reading.good ? change.better_by * reading.slip : change.slips_most))
            {
                reading = std::move(other);
                changes = true;
            }
        }
        course = course_along(reading.goings);
    }
    if (!reading.good)
        return made;

    Fvector mean{};
    for (const Going& going : reading.goings)
        mean.mad(going.way, 1.f / float(spans));
    made.kind = kind_of(track, course, reading.goings, mean);
    for (u32 foot = 0; foot < track.feet; ++foot)
        made.feet[foot] = foot_of(track, reading, foot);
    if (made.kind != Kind::Idle)
    {
        made.velocity = mean;
        made.spin = course.back().heading / made.seconds;
    }
    if (made.travels || changes)
    {
        for (u32 key = 0; key <= spans; ++key)
        {
            const s32 before = key ? s32(key - 1) : track.beside(0, -1);
            const s32 after = key < spans ? s32(key) : track.beside(spans - 1, 1);
            const Going& came = reading.goings[before < 0 ? after : before];
            const Going& goes = reading.goings[after < 0 ? before : after];
            course[key].speed = 0.5f * (flat(came.way) + flat(goes.way));
        }
        made.way = std::move(course);
    }
    return made;
}

struct Book::Entry
{
    explicit Entry(const u32 of) : motion(of) {}

    // Two may measure one motion at once: they find the same, and what came first is the answer.
    const Gait& answer_with(Gait&& measured)
    {
        auto made = std::make_unique<const Gait>(std::move(measured));
        const Gait* known = nullptr;
        if (answer.compare_exchange_strong(known, made.get(), std::memory_order_acq_rel, std::memory_order_acquire))
            return *made.release();
        return *known;
    }

    const u32 motion;
    Entry* next{};
    std::atomic<bool> asked{};
    std::atomic<const Gait*> answer{};
    TaskHandle job; // of the thread that asked first
};

// Entries are only added while the book lives, each in the row of its motion, so they are looked up without a lock.
struct Book::Pages
{
    struct Told
    {
        Legs legs;
        u32 bone_count;
    };

    std::atomic<const Told*> told{};
    std::atomic<bool> closes{};
    std::array<std::atomic<Entry*>, 256> rows{};

    Entry& entry(const u32 motion)
    {
        std::atomic<Entry*>& row = rows[motion * 0x9E3779B1u >> 24];
        Entry* first = row.load(std::memory_order_acquire);
        Entry* seen = nullptr;
        std::unique_ptr<Entry> made;
        for (;;)
        {
            for (Entry* it = first; it != seen; it = it->next)
                if (it->motion == motion)
                    return *it;
            if (!made)
                made = std::make_unique<Entry>(motion);
            seen = made->next = first;
            if (row.compare_exchange_weak(first, made.get(), std::memory_order_acq_rel, std::memory_order_acquire))
                return *made.release();
        }
    }
};

Book::Book() : m_pages(std::make_unique<Pages>()) {}

Book::~Book()
{
    // What no job has begun is not measured any more.
    m_pages->closes = true;
    for (std::atomic<Entry*>& row : m_pages->rows)
    {
        for (Entry* it = row.load(std::memory_order_acquire); it;)
        {
            if (it->job)
                TaskScheduler->Wait(it->job);
            delete it->answer.load(std::memory_order_acquire);
            delete std::exchange(it, it->next);
        }
    }
    delete m_pages->told.load(std::memory_order_acquire);
}

void Book::legs(Legs legs, const u32 bone_count)
{
    if (legs.legs.empty() || m_pages->told.load(std::memory_order_acquire))
        return;
    auto told = std::make_unique<const Pages::Told>(Pages::Told{std::move(legs), bone_count});
    const Pages::Told* nobody = nullptr;
    if (m_pages->told.compare_exchange_strong(nobody, told.get(), std::memory_order_acq_rel, std::memory_order_acquire))
        (void)told.release();
}

const Legs* Book::legs() const
{
    const Pages::Told* const told = m_pages->told.load(std::memory_order_acquire);
    return told ? &told->legs : nullptr;
}

const Gait* Book::find(const u32 motion, const std::function<Source()>& source)
{
    const Pages::Told* const told = m_pages->told.load(std::memory_order_acquire);
    if (!told)
        return nullptr;
    Entry& entry = m_pages->entry(motion);
    if (const Gait* const known = entry.answer.load(std::memory_order_acquire))
        return known;
    if (entry.asked.load(std::memory_order_relaxed) || entry.asked.exchange(true, std::memory_order_relaxed))
        return nullptr;
    entry.job = TaskScheduler->AddJob(JobPriority::Normal, "gait", [pages = m_pages.get(), &entry, asked = source()] {
        if (pages->closes.load(std::memory_order_relaxed) || entry.answer.load(std::memory_order_relaxed))
            return;
        const Pages::Told& of = *pages->told.load(std::memory_order_acquire);
        entry.answer_with(measure(of.legs, of.bone_count, asked.clip, asked.pose));
    });
    return entry.answer.load(std::memory_order_acquire);
}

const Gait& Book::now(const u32 motion, const std::function<Source()>& source)
{
    static const Gait nothing{};
    const Pages::Told* const told = m_pages->told.load(std::memory_order_acquire);
    if (!told)
        return nothing;
    Entry& entry = m_pages->entry(motion);
    if (const Gait* const known = entry.answer.load(std::memory_order_acquire))
        return *known;
    entry.asked.store(true, std::memory_order_relaxed);
    const Source asked = source();
    return entry.answer_with(measure(told->legs, told->bone_count, asked.clip, asked.pose));
}

void keep_pace(CBlend& blend, const Gait& gait, const float authored, const float body, const float seconds)
{
    if (!blend.playing || blend.stop_at_end || blend.speed <= 0.f || !gait.goes() || authored <= 0.f || seconds <= 0.f)
        return;
    // Who stands, against a wall or at a door, keeps the rate he had: a slower one would freeze him in the middle of a step.
    if (!(body >= g_pace->body_goes_from))
        return;
    const float clip = gait.kind == Kind::Loop ? gait.speed() : gait.velocity_at(blend.timeCurrent).magnitude();
    const float wanted = authored * pace(body, authored * clip).rate;
    blend.speed += (wanted - blend.speed) * springs::share(g_pace->rate_follows, seconds);
}
} // namespace gait
