// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A mover: a thing of the level that goes one way of its own and carries or blocks others - a door, a gate, a lift, a
// platform. Whatever moves it (a motor of the physics, an animation, the engine), it answers the same: where every leaf
// is and will be, and whether it is in the way of somebody who walks. It knows no object, no physics and no script.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/Tuning.h"
#include "xrCore/vector.h"

#include <optional>

// The way of one leaf: its place against its rest, in the space of the object, for a phase from 0 to 1.
struct MoverTrack
{
    enum class Kind : u8
    {
        Hinge,
        Slide,
        Keys, // evenly spaced over the phase
    };
    struct Key
    {
        Fquaternion turn;
        Fvector place;
    };

    Kind kind{Kind::Hinge};
    Fvector anchor{};
    Fvector axis{0.f, 1.f, 0.f}; // unit
    float from{}, to{}; // radians or metres at the phase 0 and at the phase 1
    xr_vector<Key> keys;

    Fmatrix pose(float phase) const
    {
        Fmatrix result;
        switch (kind)
        {
        case Kind::Hinge:
        {
            result.rotation(axis, at(phase));
            Fvector turned;
            result.transform_dir(turned, anchor);
            result.c.sub(anchor, turned);
            break;
        }
        case Kind::Slide:
            result.translate(Fvector().mul(axis, at(phase)));
            break;
        case Kind::Keys:
        {
            if (keys.empty())
            {
                result.identity();
                break;
            }
            const float place = clampr(phase, 0.f, 1.f) * float(keys.size() - 1);
            const size_t first = std::min(size_t(place), keys.size() - 1), second = std::min(first + 1, keys.size() - 1);
            const float share = place - float(first);
            Fquaternion turn;
            turn.slerp(keys[first].turn, keys[second].turn, share);
            result.mk_xform(turn, Fvector().lerp(keys[first].place, keys[second].place, share));
            break;
        }
        }
        return result;
    }

    // The phase of a leaf of a hinge or a slide that is found in this pose.
    float phase_of(const Fmatrix& pose) const
    {
        const float way = to - from;
        if (kind == Kind::Keys || fis_zero(way))
            return 0.f;

        float found;
        if (kind == Kind::Slide)
            found = pose.c.dotproduct(axis);
        else
        {
            Fvector side, turned;
            Fvector::generate_orthonormal_basis(axis, side, turned);
            pose.transform_dir(turned, side);
            found = std::atan2(Fvector().crossproduct(side, turned).dotproduct(axis), side.dotproduct(turned));
            // The same place a whole turn away, when that is nearer to the way.
            const float middle = (from + to) * 0.5f;
            if (found - middle > PI)
                found -= PI_MUL_2;
            else if (middle - found > PI)
                found += PI_MUL_2;
        }
        return clampr((found - from) / way, 0.f, 1.f);
    }

private:
    float at(float phase) const { return from + (to - from) * clampr(phase, 0.f, 1.f); }
};

struct MoverLeaf
{
    MoverTrack track;
    Fobb box; // at rest, in the space of the object
    float fastest{}; // metres a whole phase: what its farthest corner goes where the track is the quickest
};

// configs\engine\way_blocked.ltx
struct MoverRules
{
    float radius, height, step;
    float waits, free_for_good;

    void Read(const Tuning::Section& in)
    {
        in(radius, "radius", EPS_L);
        in(height, "height", 0.f);
        in(step, "step", 0.f);
        in(waits, "waits", 0.f);
        in(free_for_good, "free_for_good");
    }
};
inline const Tuning::Table<MoverRules> g_mover_rules{"engine_way_blocked"};

// Somebody who walks: an upright capsule over what a step takes.
struct MoverWalker
{
    float radius{g_mover_rules->radius};
    float height{g_mover_rules->height};
    float step{g_mover_rules->step};
    Fvector up{0.f, 1.f, 0.f};
};

// How long somebody waits for movers: as long as one is in the way, but not for ever, and a way that is free for a moment
// does not begin the wait anew.
struct MoverPatience
{
    float waited{};
    float free{};

    // Whether to stand still for this time.
    bool waits(bool in_the_way, float seconds)
    {
        if (in_the_way)
        {
            free = 0.f;
            if (waited >= g_mover_rules->waits)
                return false;
            waited += seconds;
            return true;
        }
        free += seconds;
        if (free >= g_mover_rules->free_for_good)
            waited = 0.f;
        return false;
    }
};

struct Mover
{
    Fmatrix base{Fidentity}; // the space of the object in the world
    xr_vector<MoverLeaf> leaves; // added with `add`
    Fvector middle{}; // of the room its leaves ever take, in the space of the object
    float room{-1.f}; // the radius of it; less than 0 of a mover without leaves
    float phase{};
    float rate{}; // of the phase, a second; 0 of a mover that rests
    bool cycle{}; // goes round and round; the way of any other ends at 0 and at 1

    void add(MoverTrack track, const Fobb& box)
    {
        const float fastest = fastest_of(track, box);
        const MoverLeaf& leaf = leaves.emplace_back(std::move(track), box, fastest);

        // The centre of the box at so many places of the way; between two of them the leaf goes half of the piece at most.
        const size_t places = leaf.track.kind == MoverTrack::Kind::Keys ? std::max<size_t>(leaf.track.keys.size(), 2) : 17;
        const auto centre = [&](size_t i) {
            Fvector result;
            leaf.track.pose(float(i) / float(places - 1)).transform_tiny(result, box.m_translate);
            return result;
        };
        Fvector low = centre(0), high = low;
        for (size_t i = 1; i < places; ++i)
        {
            low.min(centre(i));
            high.max(centre(i));
        }
        const Fvector its_middle = Fvector().lerp(low, high, 0.5f);
        float farthest = 0.f;
        for (size_t i = 0; i < places; ++i)
            farthest = std::max(farthest, its_middle.distance_to(centre(i)));
        const float its_room = farthest + fastest * 0.5f / float(places - 1) + box.m_halfsize.magnitude();

        // Both rooms in one.
        const float between = middle.distance_to(its_middle);
        if (room < 0.f || between + room <= its_room)
        {
            middle = its_middle;
            room = its_room;
        }
        else if (between + its_room > room)
        {
            const float both = (between + room + its_room) * 0.5f;
            middle.lerp(middle, its_middle, (both - room) / between);
            room = both;
        }
    }

    bool moves() const { return rate != 0.f; }

    // An animation that is at this time of its whole length, and goes or stands, leads it.
    void lead(float time, float length, float speed, bool goes)
    {
        const float a_second = speed / length;
        phase = clampr(time / length, 0.f, 1.f);
        const bool stands_at_end = !cycle && (a_second > 0.f ? phase >= 1.f : phase <= 0.f);
        rate = goes && !stands_at_end ? a_second : 0.f;
    }

    // Whether anything within this distance of the place may ever meet a leaf.
    bool is_near(const Fvector& place, float distance) const
    {
        Fvector centre;
        base.transform_tiny(centre, middle);
        return room >= 0.f && centre.distance_to_sqr(place) <= _sqr(room + distance);
    }

    float phase_in(float seconds) const
    {
        const float then = phase + rate * seconds;
        return cycle ? then - std::floor(then) : clampr(then, 0.f, 1.f);
    }

    // Where a leaf is, against its rest.
    Fmatrix place(size_t leaf, float at_phase) const { return Fmatrix().mul_43(base, leaves[leaf].track.pose(at_phase)); }

    Fobb box(size_t leaf, float at_phase) const
    {
        Fmatrix rest;
        leaves[leaf].box.xform_get(rest);
        Fobb result;
        result.xform_set(Fmatrix().mul_43(place(leaf, at_phase), rest));
        result.m_halfsize = leaves[leaf].box.m_halfsize;
        return result;
    }

    // The share of the way after which somebody who walks it from one moment to the other (seconds from now) touches a
    // leaf, wherever the leaf has gone by then.
    std::optional<float> meets(
        const Fvector& way_from, const Fvector& way_to, float start, float finish, const MoverWalker& walker = {}) const
    {
        if (!comes_near(way_from, way_to, walker))
            return {};
        std::optional<float> result;
        for (size_t leaf = 0; leaf < leaves.size(); ++leaf)
        {
            const float way =
                way_from.distance_to(way_to) + leaves[leaf].fastest * _abs(rate) * (finish - start);
            const std::optional<float> met = first_touch(way_from, way_to, walker, way, [&](float share) {
                return box(leaf, phase_in(start + (finish - start) * share));
            });
            if (met && (!result || *met < *result))
                result = met;
        }
        return result;
    }

    // The same for a leaf that stands.
    static std::optional<float> touches(
        const Fobb& leaf, const Fvector& way_from, const Fvector& way_to, const MoverWalker& walker = {})
    {
        return first_touch(way_from, way_to, walker, way_from.distance_to(way_to), [&](float) -> const Fobb& { return leaf; });
    }

    // From a box to a segment.
    static float distance(const Fobb& box, const Fvector& first, const Fvector& second)
    {
        const auto inside = [&box](const Fvector& point) {
            const Fvector from_centre = Fvector().sub(point, box.m_translate);
            return Fvector().set(from_centre.dotproduct(box.m_rotate.i), from_centre.dotproduct(box.m_rotate.j),
                from_centre.dotproduct(box.m_rotate.k));
        };
        const Fvector start = inside(first), way = Fvector().sub(inside(second), start);
        const auto beyond = [&](float share) {
            Fvector result;
            for (int i = 0; i < 3; ++i)
            {
                const float at = start[i] + way[i] * share;
                result[i] = at - clampr(at, -box.m_halfsize[i], box.m_halfsize[i]);
            }
            return result;
        };
        // The square of the distance is convex along the segment: its slope changes the sign once.
        float low = 0.f, high = 1.f;
        for (int i = 0; i < 16; ++i)
        {
            const float middle = (low + high) * 0.5f;
            (beyond(middle).dotproduct(way) < 0.f ? low : high) = middle;
        }
        return std::min({beyond(low).magnitude(), beyond(high).magnitude(), beyond(0.f).magnitude()});
    }

private:
    static float fastest_of(const MoverTrack& track, const Fobb& box)
    {
        const float corner = box.m_halfsize.magnitude();
        if (track.kind != MoverTrack::Kind::Keys)
        {
            const float way = _abs(track.to - track.from);
            return track.kind == MoverTrack::Kind::Slide ? way : way * (box.m_translate.distance_to(track.anchor) + corner);
        }
        float result = 0.f;
        for (size_t i = 1; i < track.keys.size(); ++i)
        {
            const MoverTrack::Key &a = track.keys[i - 1], &b = track.keys[i];
            const float alike = _abs(a.turn.x * b.turn.x + a.turn.y * b.turn.y + a.turn.z * b.turn.z + a.turn.w * b.turn.w);
            const float turn = 2.f * std::acos(std::min(1.f, alike));
            result = std::max(result, a.place.distance_to(b.place) + turn * (box.m_translate.magnitude() + corner));
        }
        return track.keys.empty() ? 0.f : result * float(track.keys.size() - 1);
    }

    // Whether a walker of this way ever gets to the room of the leaves.
    bool comes_near(const Fvector& way_from, const Fvector& way_to, const MoverWalker& walker) const
    {
        if (room < 0.f)
            return false;
        Fvector centre;
        base.transform_tiny(centre, middle);
        centre.mad(walker.up, walker.height * -0.5f);
        const Fvector way = Fvector().sub(way_to, way_from), to_centre = Fvector().sub(centre, way_from);
        const float length = way.square_magnitude();
        const float share = length > EPS_S ? clampr(to_centre.dotproduct(way) / length, 0.f, 1.f) : 0.f;
        return to_centre.distance_to_sqr(Fvector().mul(way, share)) <= _sqr(room + walker.height * 0.5f + walker.radius);
    }

    // Goes the way by the room there is: as far as neither the walker nor the leaf can have met the other. `way` is what
    // both of them go together, at the most.
    template <typename BoxAt>
    static std::optional<float> first_touch(
        const Fvector& way_from, const Fvector& way_to, const MoverWalker& walker, float way, const BoxAt& box_at)
    {
        const float low = walker.step + walker.radius, high = std::max(walker.height - walker.radius, low);
        for (float share = 0.f;;)
        {
            const Fvector feet = Fvector().lerp(way_from, way_to, share);
            const Fobb& box = box_at(share);
            const float left = way * (1.f - share);
            // Too far away for anything finer.
            const float between = Fvector().mad(feet, walker.up, (low + high) * 0.5f).distance_to(box.m_translate);
            if (between > box.m_halfsize.magnitude() + (high - low) * 0.5f + walker.radius + left)
                return {};
            const float room = distance(box, Fvector().mad(feet, walker.up, low), Fvector().mad(feet, walker.up, high)) -
                walker.radius;
            if (room <= 0.f)
                return share;
            if (share == 1.f || room > left)
                return {};
            share = std::min(1.f, share + std::max(room, walker.radius * 0.1f) / way);
        }
    }
};
