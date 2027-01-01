// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xrCore/Animation/PoseSearch.h"

#include "xrCore/Animation/SkeletonMotionDefs.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <functional>
#include <iterator>
#include <numeric>

#include <xmmintrin.h>

namespace pose_search
{
namespace
{
// Numbers of one kind, how much one of them counts, and the least difference that is seen: a kind that hardly differs
// between the clips of a table is not blown up.
struct Kind
{
    u32 first, count;
    float weight;
    float least;
};
constexpr u32 kind_count = 2 * way_count + 4;
static_assert(offsetof(Moment, goes_right) == 15 * sizeof(float) && offsetof(Moment, feet) == 17 * sizeof(float) &&
    offsetof(Moment, feet_go) == 23 * sizeof(float) && offsetof(Moment, hands) == 29 * sizeof(float));

// configs\engine\motion_search.ltx
struct Likings
{
    float speed_weight, feet_weight, feet_speed_weight, hands_weight;
    float place_seen, turn_seen, speed_seen, height_seen;

    void Read(const Tuning::Section& in)
    {
        in(speed_weight, "speed_weight", 0.f);
        in(feet_weight, "feet_weight", 0.f);
        in(feet_speed_weight, "feet_speed_weight", 0.f);
        in(hands_weight, "hands_weight", 0.f);
        in(place_seen, "place_seen", EPS_L);
        in(turn_seen, "turn_seen", EPS_L);
        in(speed_seen, "speed_seen", EPS_L);
        in(height_seen, "height_seen", EPS_L);
    }

    std::array<Kind, kind_count> kinds() const
    {
        std::array<Kind, kind_count> all{};
        u32 made = 0;
        for (u32 i = 0; i < way_count; ++i)
        {
            all[made++] = {i * 3, 2, g_way_ahead->place_weights[i], place_seen};
            all[made++] = {i * 3 + 2, 1, g_way_ahead->turn_weights[i], turn_seen};
        }
        all[made++] = {15, 2, speed_weight, speed_seen}; // how the body goes
        all[made++] = {17, 6, feet_weight, height_seen};
        all[made++] = {23, 6, feet_speed_weight, speed_seen};
        all[made++] = {29, 2, hands_weight, height_seen};
        return all;
    }
};
const Tuning::Table<Likings> g_likings{"engine_motion_search"};

// When another moment is gone on from.
struct ChoiceRules
{
    float for_going, for_loop, better_by;
    u32 closed_at_end, left_at_end, near_going;

    void Read(const Tuning::Section& in)
    {
        in(for_going, "for_going");
        in(for_loop, "for_loop");
        in(better_by, "better_by");
        in(closed_at_end, "closed_at_end");
        in(left_at_end, "left_at_end");
        in(near_going, "near_going");
    }
};
const Tuning::Table<ChoiceRules> g_choice{"engine_motion_search_choice"};

// The clips of a way of going, see alike().
struct AlikeRules
{
    float looks_around;
    float slower_by, faster_by;
    float hips_off, floor_off, feet_off, faces_off;
    float stands_under;
    u32 stands_for, least_stretch;
    float limps_over, goes_as;

    void Read(const Tuning::Section& in)
    {
        in(looks_around, "looks_around", EPS_L);
        in(slower_by, "slower_by", EPS_L);
        in(faster_by, "faster_by");
        in(hips_off, "hips_off");
        in(floor_off, "floor_off");
        in(feet_off, "feet_off");
        in(faces_off, "faces_off");
        in(stands_under, "stands_under", 0.f);
        in(stands_for, "stands_for");
        in(least_stretch, "least_stretch", 2);
        in(limps_over, "limps_over");
        in(goes_as, "goes_as", 0.f, 0.999f);
    }
};
const Tuning::Table<AlikeRules> g_alike{"engine_motion_search_alike"};

Ground evenly(const gait::Gait& gait, const float seconds)
{
    const float turned = gait.spin * seconds;
    const bool turns = _abs(turned) > 1.e-3f;
    const float along = turns ? std::sin(turned) / gait.spin : seconds;
    const float aside = turns ? (1.f - std::cos(turned)) / gait.spin : 0.5f * turned * seconds;
    const Fvector& goes = gait.velocity;
    return {goes.x * along + goes.z * aside, goes.z * along - goes.x * aside, turned};
}

float length(const Ground& step) { return std::sqrt(step.x * step.x + step.z * step.z); }

float sum_of(const __m128 four)
{
    const __m128 two = _mm_add_ps(four, _mm_movehl_ps(four, four));
    return _mm_cvtss_f32(_mm_add_ss(two, _mm_shuffle_ps(two, two, 1)));
}

// The squares of the differences added to a sum, and no further than it takes to see that they come over the limit.
float apart(const float* a, const float* b, float sum, const float limit)
{
    constexpr u32 half = columns / 2;
    for (u32 part = 0; part < columns; part += half)
    {
        __m128 squares = _mm_setzero_ps();
        for (u32 i = part; i < part + half; i += 4)
        {
            const __m128 off = _mm_sub_ps(_mm_loadu_ps(a + i), _mm_loadu_ps(b + i));
            squares = _mm_add_ps(squares, _mm_mul_ps(off, off));
        }
        sum += sum_of(squares);
        if (sum >= limit)
            return sum;
    }
    return sum;
}

// The seconds between two moments of the clip when the foot is on the ground.
float stood(const gait::Foot& foot, const float from, const float to)
{
    float seconds = 0.f;
    for (const gait::Contact& stand : foot.stands)
        seconds += std::max(0.f, std::min(stand.ends, to) - std::max(stand.begins, from));
    return seconds;
}

bool on_both_feet_alike(const gait::Gait& gait, const u32 from, const u32 to)
{
    if (gait.feet.size() < 2)
        return false;
    const float begins = float(from) * SAMPLE_SPF, ends = float(to) * SAMPLE_SPF;
    const float left = stood(gait.feet[0], begins, ends), right = stood(gait.feet[1], begins, ends);
    return left > 0.f && right > 0.f && std::max(left, right) < std::min(left, right) * g_alike->limps_over;
}
} // namespace

Ground after(const Ground& from, const Ground& step)
{
    const float sine = std::sin(from.heading), cosine = std::cos(from.heading);
    return {from.x + step.x * cosine + step.z * sine, from.z - step.x * sine + step.z * cosine, from.heading + step.heading};
}

Ground step_between(const Ground& from, const Ground& to)
{
    const float sine = std::sin(from.heading), cosine = std::cos(from.heading);
    const float x = to.x - from.x, z = to.z - from.z;
    return {x * cosine - z * sine, x * sine + z * cosine, angle_normalize_signed(to.heading - from.heading)};
}

Key look(const Bones& bones, const std::span<const Fmatrix> places, const Ground& body)
{
    const auto seen = [&](const u16 bone)
    {
        const Fvector& place = places[bone].c;
        const Ground step = step_between(body, {place.x, place.z, 0.f});
        return Fvector{step.x, place.y, step.z};
    };

    Key key;
    const Fvector pelvis = seen(bones.pelvis);
    for (u32 side = 0; side < 2; ++side)
    {
        key.feet[side] = seen(bones.feet[side]);
        key.hands[side] = bones.hands[side] < places.size() ? places[bones.hands[side]].c.y - pelvis.y : 0.f;
    }
    key.floor = std::min(key.feet[0].y, key.feet[1].y);
    key.hips = pelvis.y - key.floor;
    // Ahead of the hips is to the left of the way from the left thigh to the right one.
    const Fvector left = seen(bones.thighs[0]), right = seen(bones.thighs[1]);
    key.faces = std::atan2(left.z - right.z, right.x - left.x);
    return key;
}

Ground Clip::place(const float seconds) const
{
    if (measured.loops || measured.way.empty())
        return evenly(measured, seconds);

    const auto at = [this](const float moment)
    {
        const gait::Way way = measured.way_at(moment);
        return Ground{way.place.x, way.place.z, way.heading};
    };
    const float inside = clampr(seconds, 0.f, measured.seconds);
    Ground here = at(inside);
    const float run = std::min(g_alike->looks_around, measured.seconds);
    if (inside != seconds && run > 0.f)
    {
        const float begins = seconds < 0.f ? 0.f : measured.seconds - run;
        const Ground a = at(begins), b = at(begins + run);
        const float share = (seconds - inside) / run;
        here.x += (b.x - a.x) * share;
        here.z += (b.z - a.z) * share;
    }
    return here;
}

Ground Clip::goes(const float seconds, const gait::Pace& pace) const
{
    const float around = g_alike->looks_around, reach = around * authored * pace.rate;
    const Ground here = place(seconds);
    const Ground ahead = step_between(here, place(seconds + reach)), behind = step_between(here, place(seconds - reach));
    const float by = 1.f / (2.f * around);
    return {(ahead.x - behind.x) * by * pace.stride, (ahead.z - behind.z) * by * pace.stride,
        (ahead.heading - behind.heading) * by};
}

Moment Clip::moment(const u32 key, const gait::Pace& pace) const
{
    const float now = float(key) * SAMPLE_SPF, rate = authored * pace.rate;
    const Ground here = place(now);

    Moment shown;
    for (u32 i = 0; i < way_count; ++i)
    {
        shown.way[i] = step_between(here, place(now + g_way_ahead->times[i] * rate));
        shown.way[i].x *= pace.stride;
        shown.way[i].z *= pace.stride;
    }
    const Ground speed = goes(now, pace);
    shown.goes_right = speed.x;
    shown.goes_ahead = speed.z;

    const u32 count = u32(keys.size());
    const u32 before = key ? key - 1 : measured.loops ? count - 1 : 0;
    const u32 next = key + 1 < count ? key + 1 : measured.loops ? 0 : key;
    const u32 between = (key || measured.loops ? 1 : 0) + (key + 1 < count || measured.loops ? 1 : 0);
    const float by = between ? rate * SAMPLE_FPS / float(between) : 0.f;
    shown.feet = keys[key].feet;
    shown.hands = keys[key].hands;
    for (u32 side = 0; side < 2; ++side)
        shown.feet_go[side].sub(keys[next].feet[side], keys[before].feet[side]).mul(by);
    return shown;
}

void Likeness::goes_by(const Clip& loop)
{
    if (loop.keys.empty())
        return;
    speed = length(loop.goes(0.f));
    floor = faces = 0.f;
    for (const Key& key : loop.keys)
    {
        floor += key.floor;
        faces += key.faces;
    }
    floor /= float(loop.keys.size());
    faces /= float(loop.keys.size());
    known = true;
    stands_by(loop);
}

void Likeness::stands_by(const Clip& clip)
{
    for (const Key& key : clip.keys)
    {
        least_hips = std::min(least_hips, key.hips);
        most_hips = std::max(most_hips, key.hips);
    }
}

xr_vector<Stretch> alike(const Clip& clip, const Likeness& like)
{
    const AlikeRules& rules = *g_alike;
    xr_vector<Stretch> found;
    const u32 count = u32(clip.keys.size());
    if (!like.known || !clip.measured.travels || !clip.measured.known())
        return found;

    xr_vector<float> speeds(count);
    xr_vector<u8> fits(count);
    for (u32 i = 0; i < count; ++i)
    {
        const Key& key = clip.keys[i];
        const Ground goes = clip.goes(float(i) * SAMPLE_SPF);
        speeds[i] = length(goes);
        const bool stands = speeds[i] < rules.stands_under * like.speed;
        fits[i] = speeds[i] < like.speed / rules.slower_by &&
            (stands || _abs(std::atan2(goes.x, goes.z)) < rules.faces_off) &&
            key.hips > like.least_hips - rules.hips_off && key.hips < like.most_hips + rules.hips_off &&
            _abs(key.floor - like.floor) < rules.floor_off && angle_difference(key.faces, like.faces) < rules.faces_off &&
            std::hypot(key.feet[0].x + key.feet[1].x, key.feet[0].z + key.feet[1].z) < 2.f * rules.feet_off;
    }

    const auto goes_about = [&](const u32 key)
    {
        const auto first = speeds.begin() + (key > rules.stands_for ? key - rules.stands_for : 0);
        return *std::max_element(first, speeds.begin() + std::min(key + rules.stands_for + 1, count)) >=
            rules.stands_under * like.speed;
    };
    xr_vector<float> going;
    for (u32 from = 0; from < count;)
    {
        if (!fits[from] || !goes_about(from))
        {
            ++from;
            continue;
        }
        u32 to = from + 1;
        while (to < count && fits[to] && goes_about(to))
            ++to;

        going.clear();
        std::copy_if(speeds.begin() + from, speeds.begin() + to, std::back_inserter(going),
            [&](const float speed) { return speed >= rules.stands_under * like.speed; });
        if (to - from >= rules.least_stretch && going.size() >= rules.least_stretch / 2 &&
            on_both_feet_alike(clip.measured, from, to))
        {
            const auto most = going.begin() + size_t(float(going.size()) * rules.goes_as);
            std::nth_element(going.begin(), most, going.end());
            if (like.speed < *most * rules.faster_by)
                found.push_back({from, to, gait::pace(like.speed, *most)});
        }
        from = to;
    }
    return found;
}

void Table::add(const u32 motion, const u32 first_key, const bool loops, const std::span<const Moment> moments)
{
    const u32 count = u32(moments.size()), open = loops ? count : count - std::min(count, g_choice->closed_at_end);
    if (!open)
        return;

    const u32 first = size();
    m_rows.resize(first + count);
    for (u32 i = 0; i < count; ++i)
    {
        Row& row = m_rows[first + i];
        std::memcpy(row.of.data(), &moments[i], sizeof(row.of));
        if (!std::ranges::all_of(row.of, [](const float number) { return std::isfinite(number); }))
        {
            m_rows.resize(first);
            return;
        }
    }
    m_parts.push_back({motion, first_key, first, count, open, loops});
}

void Table::settle()
{
    const std::array kinds = g_likings->kinds();
    const float all = std::accumulate(kinds.begin(), kinds.end(), 0.f,
        [](const float sum, const Kind& kind) { return sum + kind.weight * float(kind.count); });
    m_scale.fill(0.f);
    for (const Kind& kind : kinds)
    {
        std::array<double, 6> middle{};
        for (const Row& row : m_rows)
            for (u32 i = 0; i < kind.count; ++i)
                middle[i] += row.of[kind.first + i];
        for (double& number : middle)
            number /= std::max<double>(double(m_rows.size()), 1.);

        double off = 0.;
        for (const Row& row : m_rows)
        {
            double square = 0.;
            for (u32 i = 0; i < kind.count; ++i)
            {
                const double from_middle = row.of[kind.first + i] - middle[i];
                square += from_middle * from_middle;
            }
            off += std::sqrt(square);
        }
        const float differs = m_rows.empty() ? 0.f : float(off / double(m_rows.size()));
        std::fill_n(m_scale.begin() + kind.first, kind.count, std::sqrt(kind.weight / all) / std::max(differs, kind.least));
    }
    for (Row& row : m_rows)
        std::ranges::transform(row.of, m_scale, row.of.begin(), std::multiplies{});
}

const Table::Part& Table::part_of(const u32 row) const
{
    return *std::prev(std::ranges::upper_bound(m_parts, row, {}, &Part::first));
}

u32 Table::row_of(const u32 motion, const float seconds) const
{
    const int key = iFloor(seconds * SAMPLE_FPS + 0.5f);
    for (const Part& part : m_parts)
    {
        if (part.motion != motion)
            continue;
        const int count = int(part.count), index = key - int(part.first_key);
        if (part.loops)
            return part.first + u32((index % count + count) % count);
        if (index >= 0 && index < count - int(g_choice->left_at_end))
            return part.first + u32(index);
    }
    return nobody;
}

bool Table::runs_out(const u32 row) const
{
    const Part& part = part_of(row);
    return row - part.first >= part.open;
}

Table::Place Table::place_of(const u32 row) const
{
    const Part& part = part_of(row);
    return {part.motion, float(part.first_key + row - part.first) * SAMPLE_SPF};
}

Moment Table::moment_of(const u32 row) const
{
    Row plain;
    std::ranges::transform(m_rows[row].of, m_scale, plain.of.begin(),
        [](const float number, const float scale) { return scale > 0.f ? number / scale : 0.f; });
    Moment moment;
    std::memcpy(static_cast<void*>(&moment), plain.of.data(), sizeof(moment));
    return moment;
}

bool Table::scaled(const Moment& moment, Row& row) const
{
    std::memcpy(row.of.data(), &moment, sizeof(row.of));
    std::ranges::transform(row.of, m_scale, row.of.begin(), std::multiplies{});
    return std::ranges::all_of(row.of, [](const float number) { return std::isfinite(number); });
}

float Table::cost(const Moment& wanted, const u32 row) const
{
    Row asked;
    return scaled(wanted, asked) ? apart(m_rows[row].of.data(), asked.of.data(), 0.f, FLT_MAX) : FLT_MAX;
}

Table::Answer Table::search(const Question& question) const
{
    Answer best;
    Row asked;
    if (!scaled(question.wanted, asked))
        return best;

    // What speaks for the row that plays and for a clip that goes on for ever is in the measure of the cost. A better row has
    // to be better by a share too, so that two of a kind do not take turns.
    const float for_going = g_choice->for_going, for_loop = g_choice->for_loop;
    const u32 near_going = g_choice->near_going;
    const u32 going = question.going < size() ? question.going : nobody;
    const Part* const goes_on = going != nobody ? &part_of(going) : nullptr;
    float limit = FLT_MAX;
    if (goes_on)
    {
        best = {going, apart(m_rows[going].of.data(), asked.of.data(), 0.f, FLT_MAX)};
        const bool favoured = !question.changed && !runs_out(going);
        limit = (favoured ? best.cost * g_choice->better_by - for_going : best.cost) - (goes_on->loops ? for_loop : 0.f);
    }

    const auto barred = [&](const Part& part, const u32 row)
    {
        if (std::ranges::find(question.played, row) != question.played.end())
            return true;
        if (&part != goes_on)
            return false;
        const u32 away = row > going ? row - going : going - row;
        return std::min(away, part.loops ? part.count - away : away) <= near_going;
    };
    for (const Part& part : m_parts)
    {
        const float bias = part.loops ? -for_loop : 0.f;
        if (bias >= limit)
            continue;
        for (u32 row = part.first; row < part.first + part.open; ++row)
        {
            const float apart_by = apart(m_rows[row].of.data(), asked.of.data(), bias, limit);
            if (apart_by >= limit || barred(part, row))
                continue;
            limit = apart_by;
            best = {row, apart_by - bias};
        }
    }
    return best;
}
} // namespace pose_search
