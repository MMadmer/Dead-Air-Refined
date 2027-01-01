// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "SkinVertex.h"
#include "xrCore/Tuning.h"

namespace xray::render
{
// The marks the world carries - bullet holes, blood, scorch - as boxes that project a picture onto what lies in them
// (da_decals.h draws them). Nothing here knows the renderer.

// configs\engine\marks.ltx.
struct MarkRules
{
    u32 budget, of_effects;
    float level_reach, body_reach, same, turn, body_size, large_from, large_depth, least_depth, flattened, ageing_in_view,
        smallest, blood_on_grass;
    xr_string blood_name;

    void Read(const Tuning::Section& in)
    {
        in(budget, "budget", 1, 1 << 16);
        in(of_effects, "of_effects", 0, 1 << 16);
        in(level_reach, "level_reach");
        in(body_reach, "body_reach");
        in(same, "same");
        in(turn, "turn");
        in(body_size, "body_size", 0.01f);
        in(large_from, "large_from");
        in(large_depth, "large_depth");
        in(least_depth, "least_depth", 0.001f);
        in(flattened, "flattened");
        in(ageing_in_view, "ageing_in_view", 0.f);
        in(smallest, "smallest", 0.01f);
        in(blood_name, "blood_name");
        in(blood_on_grass, "blood_on_grass");
    }
};
inline const Tuning::Table<MarkRules> g_mark_rules{"engine_marks"};

// The box: x points along the picture's width, y up it, z into the surface. Each is a half axis, its length the half
// extent; together they turn as a camera's do.
struct DecalBox
{
    Fvector x, y, z, c;
};

// The box of a mark of the half size `size` at a point of a surface with the unit normal `normal`. The picture stands
// upright on a wall, turned by `angle`.
DecalBox decal_box(const Fvector& point, const Fvector& normal, float size, float angle);

// The box carried by a transform. The transform may shear and scale, as the blended bones of a skin do: the box stays a
// box, its size changed by the scale along the picture's width.
DecalBox decal_carry(const Fmatrix& transform, const DecalBox& box);

// Whether the whole picture lies on a surface: `ray(from, direction, range)` meets one at every corner, from one end of the
// box to the other, or on the way to the corner, where what it meets hides that part of the picture.
template <typename Ray>
bool decal_rests(const DecalBox& box, const Ray& ray)
{
    const float depth = box.z.magnitude();
    Fvector into, above;
    into.div(box.z, depth);
    // The way to a corner runs a centimetre before the surface.
    above.mad(box.c, into, -.01f);
    for (u32 i = 0; i < 4; ++i)
    {
        Fvector way, from;
        way.mul(box.x, i & 1 ? 1.f : -1.f).mad(box.y, i & 2 ? 1.f : -1.f);
        from.add(box.c, way).sub(box.z);
        if (ray(from, into, depth * 2.f))
            continue;
        const float length = way.magnitude();
        if (!ray(above, way.div(length), length))
            return false;
    }
    return true;
}

// Where a mark on a body holds: up to four bones, by share. One bone and the whole share is a rigid part.
struct DecalHold
{
    u16 bone[kSkinLinks]{};
    float share[kSkinLinks]{};

    // The strongest links of a face at a point of it given by the shares of its vertices.
    static DecalHold of(const SkinVertex (&face)[3], const float (&at)[3]);

    // The blended matrix of the bones: `matrix(id)` is a bone's.
    template <typename Bones>
    Fmatrix pose(const Bones& matrix) const
    {
        Fmatrix out;
        out.identity();
        out.i.set(0.f, 0.f, 0.f);
        out.j.set(0.f, 0.f, 0.f);
        out.k.set(0.f, 0.f, 0.f);
        for (u32 i = 0; i < kSkinLinks; ++i)
        {
            if (share[i] <= 0.f)
                continue;
            const Fmatrix& m = matrix(bone[i]);
            out.i.mad(m.i, share[i]);
            out.j.mad(m.j, share[i]);
            out.k.mad(m.k, share[i]);
            out.c.mad(m.c, share[i]);
        }
        return out;
    }
};

// Whether a mark lies on a surface of the forward pass, which the G-buffer does not hold - the glass of a window: it is
// drawn on the plane it was made on as well.
enum class DecalPane : u8
{
    unknown,
    no,
    yes
};

struct DecalMark
{
    // In the world; on a body, in the pose its skin was made in.
    DecalBox box;
    float life; // seconds left
    u16 look; // the picture, a number of the owner of the marks
    const void* body{}; // whose it is, nothing: the level's
    const Fmatrix* transform{}; // the body's
    DecalHold hold;
    DecalPane pane{};
    u32 born{};
};

class DecalMarks
{
public:
    // It takes the place of the mark it covers, or, the budget spent, of the oldest one. `at` is the point it was made at,
    // in the space of the body.
    void add(const DecalMark& mark, const Fvector& at);
    void remove(const void* body);
    void clear();

    // Drops what `gone` says of (mark, the point it was made at), which may change the marks that stay.
    template <typename Gone>
    void remove_if(const Gone& gone)
    {
        for (u32 i = 0; i < u32(m_marks.size());)
        {
            if (gone(m_marks[i], m_points[i]))
                drop(i);
            else
                ++i;
        }
    }

    u32 size() const { return u32(m_marks.size()); }
    const DecalMark& operator[](u32 i) const { return m_marks[i]; }

private:
    void drop(u32 i);

    // In step: the search for a double reads the points alone.
    xr_vector<DecalMark> m_marks;
    xr_vector<Fvector> m_points;
    u32 m_born{};
};

// How a mark's picture meets the surface, from the blend of its own shader: the colour that leaves the surface as it is,
// and what of the picture fades to it.
struct DecalBlend
{
    float neutral; // the colour a faded mark has
    float colour; // 1: the colour fades to it
    float alpha; // 1: the alpha fades to nothing
};
DecalBlend decal_blend(gvk::LegacyBlend source, gvk::LegacyBlend destination);
} // namespace xray::render
