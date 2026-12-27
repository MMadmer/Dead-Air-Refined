// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "creature/way_ahead.h"

#include <algorithm>
#include <cmath>

namespace way
{
namespace
{
constexpr float nothing = 1e-4f; // metres, and metres a second

// The piece of the way it is in: at a corner, the one behind it.
u32 piece_at(const Ahead& ahead, const float along)
{
    u32 piece = 0;
    while (piece + 2 < ahead.count && ahead.points[piece + 1].along <= along)
        ++piece;
    return piece;
}

// What the way asks for further on: no more than this speed there.
struct Gate
{
    float along{}, speed{};
};

// The gates in front of a place, nearest first.
struct Gates
{
    std::array<Gate, Ahead::most_points> all{};
    u32 count{};

    Gates(const Ahead& ahead, const u32 piece, const float along)
    {
        const u32 last = ahead.count - 1;
        for (u32 point = piece + 1; point <= last; ++point)
        {
            const Point& there = ahead.points[point];
            if (there.along <= along)
                continue;
            if (point < last)
                all[count++] = {there.along, std::max(there.most_speed, 0.f)};
            else if (ahead.ends)
                all[count++] = {there.along, 0.f};
            else if (there.most_speed > 0.f)
                all[count++] = {there.along, there.most_speed};
        }
    }

    const Gate* begin() const { return all.data(); }
    const Gate* end() const { return all.data() + count; }
};
} // namespace

State advance(const Ahead& ahead, const State& state, const Pull& pull, const float seconds)
{
    State now{std::max(state.along, 0.f), std::max(state.speed, 0.f)};
    if (ahead.count < 2 || !(seconds > 0.f))
        return {now.along, ahead.count < 2 ? 0.f : now.speed};

    const float whole = ahead.length();
    const float rises = std::max(pull.rises, 0.f), falls = std::max(pull.falls, 0.f);
    float left = seconds;
    // From one change of the pull to the next, each piece solved exactly: at a point, at the speed the place allows, and where
    // braking for a gate has to begin. A point brings about four of them at most.
    for (u32 change = 0; change < 8 * Ahead::most_points && left > 0.f; ++change)
    {
        if (whole - now.along <= nothing)
            return {whole, ahead.ends ? 0.f : now.speed};

        const u32 piece = piece_at(ahead, now.along);
        const float allowed = std::max(ahead.points[piece].most_speed, 0.f);
        const Gates gates(ahead, piece, now.along);

        if (falls <= 0.f)
            now.speed = std::min(now.speed, allowed);
        if (rises <= 0.f && now.speed < allowed)
        {
            now.speed = allowed;
            if (falls > 0.f)
                for (const Gate& gate : gates)
                    now.speed = std::min(
                        now.speed, std::sqrt(gate.speed * gate.speed + 2.f * falls * (gate.along - now.along)));
        }
        if (std::fabs(now.speed - allowed) <= nothing)
            now.speed = allowed;

        // How hard it has to brake now: a little early rather than late, and for the end as hard as it takes.
        float brakes = 0.f;
        if (falls > 0.f)
        {
            for (const Gate& gate : gates)
            {
                if (now.speed <= gate.speed)
                    continue;
                const float needs =
                    (now.speed * now.speed - gate.speed * gate.speed) / (2.f * (gate.along - now.along));
                if (needs >= falls * 0.999f)
                    brakes = std::max(brakes, gate.along == whole && ahead.ends ? needs : std::min(needs, falls));
            }
        }
        const bool for_gate = brakes > 0.f;
        if (!for_gate && now.speed > allowed)
            brakes = falls;

        const float squared = now.speed * now.speed;
        const float to_point = ahead.points[piece + 1].along - now.along;
        float way = to_point; // until the next change
        float reached = -1.f; // the speed it is to have there, where that is known
        float pulls = 0.f;
        if (brakes > 0.f)
        {
            pulls = -brakes;
            if (const float to_slower = (squared - allowed * allowed) / (2.f * brakes); !for_gate && to_slower < way)
            {
                way = to_slower;
                reached = allowed;
            }
        }
        else
        {
            if (now.speed < allowed)
            {
                pulls = rises;
                if (const float to_allowed = (allowed * allowed - squared) / (2.f * rises); to_allowed < way)
                {
                    way = to_allowed;
                    reached = allowed;
                }
            }
            if (falls > 0.f)
            {
                for (const Gate& gate : gates)
                {
                    const float room = gate.speed * gate.speed + 2.f * falls * (gate.along - now.along) - squared;
                    if (const float to_braking = std::max(room, 0.f) / (2.f * (pulls + falls)); to_braking < way)
                    {
                        way = to_braking;
                        reached = -1.f;
                    }
                }
            }
        }

        if (reached < 0.f)
            reached = std::sqrt(std::max(squared + 2.f * pulls * way, 0.f));
        const float mean = 0.5f * (now.speed + reached);
        if (mean <= 0.f)
            break; // it stands, and nothing here lets it go
        const float takes = way / mean;
        if (takes > left)
        {
            now.along += (now.speed + 0.5f * pulls * left) * left;
            now.speed = std::max(now.speed + pulls * left, 0.f);
            left = 0.f;
        }
        else
        {
            now.along = way == to_point ? ahead.points[piece + 1].along : now.along + way;
            now.speed = reached;
            left -= takes;
        }
    }
    now.along = std::min(now.along, whole);
    return now;
}

Fvector place_at(const Ahead& ahead, const float along)
{
    if (!ahead.count)
        return {0.f, 0.f, 0.f};
    if (ahead.count == 1 || along <= ahead.points[0].along)
        return ahead.points[0].place;
    const u32 piece = piece_at(ahead, along);
    const Point &from = ahead.points[piece], &to = ahead.points[piece + 1];
    const float length = to.along - from.along;
    return length > 0.f ? Fvector().lerp(from.place, to.place, clampr((along - from.along) / length, 0.f, 1.f)) : to.place;
}

Fvector direction_at(const Ahead& ahead, const float along)
{
    if (ahead.count < 2)
        return {0.f, 0.f, 0.f};
    const auto of = [&ahead](const u32 piece, Fvector& direction) {
        direction.sub(ahead.points[piece + 1].place, ahead.points[piece].place);
        direction.y = 0.f;
        const float length = direction.magnitude();
        if (length <= nothing)
            return false;
        direction.div(length);
        return true;
    };
    // A piece too short to lead anywhere, or one straight up, goes as the next one does, and at the end as the last one did.
    const u32 here = piece_at(ahead, along);
    Fvector direction;
    for (u32 piece = here; piece + 1 < ahead.count; ++piece)
        if (of(piece, direction))
            return direction;
    for (u32 piece = here; piece-- > 0;)
        if (of(piece, direction))
            return direction;
    return {0.f, 0.f, 0.f};
}
} // namespace way
