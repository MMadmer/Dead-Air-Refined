// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A mover: a thing of the level that goes one way of its own and carries or blocks others - a door, a gate, a lift, a
// platform. Whatever moves it (a motor of the physics, an animation, the engine), it answers the same: where every leaf
// is and will be, how fast its matter goes at a point, and whether it is in the way of somebody who walks. It knows no
// object, no physics and no script.
#pragma once

#include "xrCore/xrCore.h"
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
};

// Somebody who walks: an upright capsule over what a step takes.
struct MoverWalker
{
    float radius{0.3f};
    float height{1.8f};
    float step{0.4f};
    Fvector up{0.f, 1.f, 0.f};
};

struct Mover
{
    Fmatrix base{Fidentity}; // the space of the object in the world
    xr_vector<MoverLeaf> leaves;
    float phase{};
    float rate{}; // of the phase, a second; 0 of a mover that rests
    bool cycle{}; // goes round and round; the way of any other ends at 0 and at 1

    bool moves() const { return rate != 0.f; }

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

    // Radians a second, around the axis it is given along.
    Fvector turning(size_t leaf) const
    {
        const MoverTrack& track = leaves[leaf].track;
        Fvector result{};
        if (track.kind == MoverTrack::Kind::Hinge)
            result.mul(track.axis, (track.to - track.from) * rate);
        else if (track.kind == MoverTrack::Kind::Keys && moves())
        {
            Fmatrix before, after;
            float time;
            around_now(track, before, after, time);
            // The turn of a short while, from what it does to the three axes.
            for (int i = 0; i < 3; ++i)
                result.add(Fvector().crossproduct(axis_of(before, i), axis_of(after, i)));
            result.mul(0.5f / time);
        }
        base.transform_dir(result);
        return result;
    }

    // The velocity of the leaf's matter at a point of the world.
    Fvector velocity_at(size_t leaf, const Fvector& point) const
    {
        const MoverTrack& track = leaves[leaf].track;
        Fvector result{};
        if (track.kind == MoverTrack::Kind::Slide)
            result.mul(track.axis, (track.to - track.from) * rate);
        else if (moves())
        {
            Fvector here;
            Fmatrix().invert(base).transform_tiny(here, point);
            if (track.kind == MoverTrack::Kind::Hinge)
                result.crossproduct(
                    Fvector().mul(track.axis, (track.to - track.from) * rate), Fvector().sub(here, track.anchor));
            else
            {
                Fmatrix before, after;
                float time;
                around_now(track, before, after, time);
                Fvector matter, then;
                Fmatrix().invert(before).transform_tiny(matter, here);
                after.transform_tiny(then, matter);
                result.sub(then, here).div(time);
            }
        }
        base.transform_dir(result);
        return result;
    }

    // The share of the way after which somebody who walks it from one moment to the other (seconds from now) touches a
    // leaf, wherever the leaf has gone by then.
    std::optional<float> meets(
        const Fvector& way_from, const Fvector& way_to, float start, float finish, const MoverWalker& walker = {}) const
    {
        return first_touch(way_from, way_to, walker, _abs(rate) * (finish - start),
            [&](float share) { return phase_in(start + (finish - start) * share); });
    }

    bool blocks(const Fvector& way_from, const Fvector& way_to, float start, float finish, const MoverWalker& walker = {}) const
    {
        return meets(way_from, way_to, start, finish, walker).has_value();
    }

    // The same for a mover that stands at this phase all the while.
    std::optional<float> crosses(
        const Fvector& way_from, const Fvector& way_to, float at_phase, const MoverWalker& walker = {}) const
    {
        return first_touch(way_from, way_to, walker, 0.f, [&](float) { return at_phase; });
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
    static const Fvector& axis_of(const Fmatrix& form, int axis) { return axis == 0 ? form.i : axis == 1 ? form.j : form.k; }

    // The poses a hundredth of the way before and after, and the seconds between them.
    void around_now(const MoverTrack& track, Fmatrix& before, Fmatrix& after, float& time) const
    {
        const float low = std::max(phase - 0.01f, 0.f), high = std::min(phase + 0.01f, 1.f);
        before = track.pose(low);
        after = track.pose(high);
        time = (high - low) / rate;
    }

    // How far the farthest corner of a leaf goes in this much of the phase.
    float reach(const MoverLeaf& leaf, float share_of_phase) const
    {
        if (fis_zero(share_of_phase))
            return 0.f;
        const MoverTrack& track = leaf.track;
        const float corner = leaf.box.m_halfsize.magnitude();
        if (track.kind != MoverTrack::Kind::Keys)
        {
            const float way = _abs(track.to - track.from) * share_of_phase;
            return track.kind == MoverTrack::Kind::Slide ? way :
                                                           way * (leaf.box.m_translate.distance_to(track.anchor) + corner);
        }
        float fastest = 0.f;
        for (size_t i = 1; i < track.keys.size(); ++i)
        {
            const MoverTrack::Key &a = track.keys[i - 1], &b = track.keys[i];
            const float alike = _abs(a.turn.x * b.turn.x + a.turn.y * b.turn.y + a.turn.z * b.turn.z + a.turn.w * b.turn.w);
            const float turn = 2.f * std::acos(std::min(1.f, alike));
            fastest = std::max(fastest, a.place.distance_to(b.place) + turn * (leaf.box.m_translate.magnitude() + corner));
        }
        return fastest * float(track.keys.size() - 1) * share_of_phase;
    }

    // Goes the way by the room there is: as far as neither the walker nor the leaf can have met the other.
    template <typename PhaseAt>
    std::optional<float> first_touch(const Fvector& way_from, const Fvector& way_to, const MoverWalker& walker,
        float share_of_phase, const PhaseAt& phase_at) const
    {
        const float low = walker.step + walker.radius, high = std::max(walker.height - walker.radius, low);
        std::optional<float> result;
        for (size_t leaf = 0; leaf < leaves.size(); ++leaf)
        {
            const float way = way_from.distance_to(way_to) + reach(leaves[leaf], share_of_phase);
            for (float share = 0.f; !result || share < *result;)
            {
                const Fvector feet = Fvector().lerp(way_from, way_to, share);
                const float room = distance(box(leaf, phase_at(share)), Fvector().mad(feet, walker.up, low),
                                       Fvector().mad(feet, walker.up, high)) - walker.radius;
                if (room <= 0.f)
                {
                    result = share;
                    break;
                }
                if (share == 1.f || room > way * (1.f - share))
                    break;
                share = std::min(1.f, share + std::max(room, walker.radius * 0.1f) / way);
            }
        }
        return result;
    }
};
