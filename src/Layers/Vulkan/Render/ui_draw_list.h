// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The order of what the interface draws. A primitive joins an earlier run of the same key when nothing drawn between
// them covers any of its pixels; a run is one draw call. The list knows rectangles and keys only: what a shader is and
// where the vertices lie is its owner's (dxUIRender).
#pragma once

#include "xrCore/_rect.h"
#include "xrCommon/xr_vector.h"

#include <limits>

namespace xray::render
{
class UIDrawList
{
public:
    enum class Kind : u8
    {
        Quads,
        Lines,
        Shapes
    };

    // Pixels of the screen, the right and the bottom edge outside.
    struct Bounds
    {
        float x1, y1, x2, y2;

        void add(float left, float top, float right, float bottom)
        {
            x1 = std::min(x1, left);
            y1 = std::min(y1, top);
            x2 = std::max(x2, right);
            y2 = std::max(y2, bottom);
        }
        // Two rectangles with a common edge share no pixel.
        bool overlaps(const Bounds& b) const { return x1 < b.x2 && b.x1 < x2 && y1 < b.y2 && b.y1 < y2; }

        static constexpr Bounds none()
        {
            constexpr float far_away = std::numeric_limits<float>::max();
            return {far_away, far_away, -far_away, -far_away};
        }
        // Covers everything: nothing passes it.
        static constexpr Bounds all()
        {
            constexpr float far_away = std::numeric_limits<float>::max();
            return {-far_away, -far_away, far_away, far_away};
        }
    };

    struct Key
    {
        const void* shader{};
        u32 world{}; // the plane pttLIT lies in, counted from one; 0: the screen
        u32 alone{}; // not 0: the primitive draws alone, whatever follows it
        Kind kind{};
        bool clipped{};
        Irect scissor{}; // read when clipped

        bool operator==(const Key& k) const
        {
            return shader == k.shader && world == k.world && !alone && !k.alone && kind == k.kind &&
                clipped == k.clipped &&
                (!clipped || (scissor.x1 == k.scissor.x1 && scissor.y1 == k.scissor.y1 &&
                    scissor.x2 == k.scissor.x2 && scissor.y2 == k.scissor.y2));
        }
    };

    static constexpr u32 End = u32(-1);

    struct Primitive
    {
        Bounds bounds;
        u32 first, count; // in the owner's array of the kind
        u32 next;         // of the same run
    };
    struct Run
    {
        Key key;
        Bounds bounds;
        u32 first, last; // primitives
        u32 count;       // elements of all of them
    };

    enum class Cut : u8
    {
        Nothing, // no pixel is left
        Part,
        Whole // the rectangle cuts no pixel off
    };
    static Cut Clip(const Bounds& bounds, const Irect& scissor);

    // The run the primitive joined: the last one of Runs() when it made its own.
    u32 Add(const Key& key, const Bounds& bounds, u32 first, u32 count);

    const xr_vector<Run>& Runs() const { return m_runs; }
    const Primitive& At(u32 primitive) const { return m_primitives[primitive]; }
    bool Empty() const { return m_runs.empty(); }
    void Clear()
    {
        m_runs.clear();
        m_primitives.clear();
    }

private:
    xr_vector<Run> m_runs;
    xr_vector<Primitive> m_primitives;
};
} // namespace xray::render
