// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The arithmetic of what returns the light of a lamp to the one who bears it: eyes of animals and road signs
// (docs/dead-air/SPECULAR.md, "Eyes and signs"). The shaders have the same lobe and the same record (r3\da_retro.h):
// change both or neither. Apart from the renderer, for the tests.
#pragma once

#include "xrCore/Tuning.h"
#include "xrCore/xrCore.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace xray::render::retro
{
// configs\engine\returned_light.ltx.
struct EyesInTheDark
{
    float strength, spread, radius;
    float hidden, open;

    void Read(const Tuning::Section& in)
    {
        in(strength, "strength");
        in(spread, "spread");
        in(radius, "radius");
        in(hidden, "hidden", 0.f, 1.f);
        in(open, "open", hidden + EPS, 1.f);
    }
};
inline const Tuning::Table<EyesInTheDark> g_eyes_in_the_dark{"engine_returned_light_eyes"};

// The lamps one eye or one draw of a sheet takes.
constexpr u32 kLamps = 4;
// The parts of one picture that return light.
constexpr u32 kParts = 8;

// The lobe ends where tan^2 of the angle between the normal and the half vector is this many times its width.
constexpr float kLobeEdge = 15.f;

// The width of the lobe, tan^2 of that angle again, that leaves half of the light at `spread` degrees between the lamp and
// the viewer.
inline float lobe_width(float spread)
{
    const float t = std::tan(deg2rad(spread) * .5f);
    return t * t / (std::sqrt(2.f) - 1.f);
}

// The share of the light at tan^2 of the angle `t`.
inline float lobe(float t, float width)
{
    const float k = 1.f / (1.f + t / width);
    return std::max(k * k - 1.f / 256.f, 0.f) * (256.f / 255.f);
}

// Past this angle between the lamp and the viewer, radians, nothing returns, whichever way the surface looks: the half
// vector of the mirrored view stands off the normal by no less than half of the angle.
inline float lobe_reach(float width) { return 2.f * std::atan(std::sqrt(kLobeEdge * width)); }

// tan^2 of the angle between the normal and the half vector of the lamp's direction and of the view mirrored about the
// normal. All three are of unit length.
inline float half_angle(const Fvector& normal, const Fvector& to_lamp, const Fvector& to_viewer)
{
    Fvector along;
    along.sub(to_lamp, to_viewer);
    along.mad(normal, -along.dotproduct(normal));
    const float across = normal.dotproduct(to_lamp) + normal.dotproduct(to_viewer);
    return along.square_magnitude() / std::max(across * across, 1e-6f);
}

struct Lamp
{
    Fvector place;
    float inv_reach2; // 1 / its reach^2
    Fvector dir;
    float cos_half; // of its cone; below -1 it shines every way
    u32 index; // its record
};

// Whether a surface within the sphere may return light of the lamp to the viewer.
inline bool may_return(const Fvector& centre, float radius, const Fvector& viewer, const Lamp& lamp, float reach)
{
    // Of the arccosines below.
    constexpr float kSlack = 1e-3f;
    Fvector to_lamp, to_viewer;
    to_lamp.sub(lamp.place, centre);
    to_viewer.sub(viewer, centre);
    const float lamp_at = to_lamp.magnitude(), viewer_at = to_viewer.magnitude();
    if (lamp_at <= radius)
        return true;
    if ((lamp_at - radius) * (lamp_at - radius) * lamp.inv_reach2 >= 1.f)
        return false;
    const auto angle = [](float cosine) { return std::acos(std::clamp(cosine, -1.f, 1.f)); };
    const float wide = std::asin(radius / lamp_at) + kSlack;
    if (lamp.cos_half >= -1.f && angle(-to_lamp.dotproduct(lamp.dir) / lamp_at) - wide > angle(lamp.cos_half))
        return false;
    if (viewer_at <= radius)
        return true;
    return angle(to_lamp.dotproduct(to_viewer) / (lamp_at * viewer_at)) - wide - std::asin(radius / viewer_at) <= reach;
}

// The share of the light of the lamp's cone and lobe that a point which looks at the viewer returns to him, without the
// falloff.
inline float returned(const Fvector& point, const Fvector& to_viewer, const Lamp& lamp, float width)
{
    Fvector to_lamp;
    to_lamp.sub(lamp.place, point);
    const float d2 = to_lamp.square_magnitude();
    if (d2 * lamp.inv_reach2 >= 1.f || d2 <= EPS)
        return 0.f;
    to_lamp.mul(1.f / std::sqrt(d2));
    if (-to_lamp.dotproduct(lamp.dir) < lamp.cos_half)
        return 0.f;
    return lobe(half_angle(to_viewer, to_lamp, to_viewer), width);
}

// An eye of a model: in the pose the model rests in, or in the world.
struct Eye
{
    Fvector place;
    Fvector axis; // the way it looks
    Fvector light; // the share of the light it returns, by its colour
    float radius;
    float width; // of its lobe
    u16 bone;
};

// The disc of an eye on the screen. It is never drawn narrower than two pixels across: what it is widened by leaves its
// light, so that a far eye is a faint point that holds still and not one that comes and goes between the pixels.
struct Footprint
{
    float wide, narrow; // half of it along the disc's long and short way
    float share; // of the light
};

// `facing`: the cosine between the eye's axis and the view. `pixel`: the size of a pixel where the eye is.
inline Footprint footprint(float radius, float facing, float pixel)
{
    Footprint out;
    out.wide = std::max(radius, pixel);
    out.narrow = std::max(radius * facing, pixel);
    // The soft edge, a pixel wide, adds its own part to the area.
    const float edge = pixel / out.narrow;
    out.share = radius * radius * facing / (out.wide * out.narrow * (1.f + edge * edge / 12.f));
    return out;
}

// How much of the pupil is seen at the angle: the lids and the socket hide it from the side.
inline float opened(float facing)
{
    const float hidden = g_eyes_in_the_dark->hidden, open = g_eyes_in_the_dark->open;
    const float t = std::clamp((facing - hidden) / (open - hidden), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

// A disc to draw, as r3\da_retro_eyes.vs reads it.
struct EyeRecord
{
    Fvector4 place; // world; the width of the lobe
    Fvector4 wide, narrow; // the halves of the disc; how many pixels the short one is, -
    Fvector4 light;
    u32 lamps[kLamps]; // the number of the lamp among the grid's and one, its share that reaches the eye << 16, 255 all
};
static_assert(sizeof(EyeRecord) == 80, "r3\\da_retro.h: DA_RETRO_EYE_STRIDE");

inline u32 pack_lamp(u32 index, float share) { return (index + 1) | u32(std::clamp(share, 0.f, 1.f) * 255.f + .5f) << 16; }

// The disc of an eye the viewer sees, `pixel` being the size of a pixel a metre away. False where nothing of it is seen.
inline bool make_disc(const Eye& eye, const Fvector& viewer, float pixel, EyeRecord& out)
{
    Fvector to_viewer;
    to_viewer.sub(viewer, eye.place);
    const float away = to_viewer.magnitude();
    if (away <= eye.radius)
        return false;
    to_viewer.mul(1.f / away);
    const float facing = eye.axis.dotproduct(to_viewer);
    const float seen = opened(facing);
    if (seen <= 0.f)
        return false;

    const Footprint disc = footprint(eye.radius, facing, pixel * away);
    // The short way of the disc lies where its axis leans to.
    Fvector lean, side;
    lean.mad(eye.axis, to_viewer, -facing);
    if (lean.square_magnitude() < 1e-6f)
        lean.crossproduct(to_viewer, std::abs(to_viewer.y) < .9f ? Fvector{0.f, 1.f, 0.f} : Fvector{1.f, 0.f, 0.f});
    lean.normalize();
    side.crossproduct(to_viewer, lean);

    // It stands before the head it is of: moved along the ray of view, it stays where it was on the screen.
    const float before = std::min(disc.wide + eye.radius, away * .5f);
    const float scale = 1.f - before / away;
    Fvector place;
    place.mad(eye.place, to_viewer, before);
    side.mul(disc.wide * scale);
    lean.mul(disc.narrow * scale);
    const float light = disc.share * seen;
    out.place.set(place.x, place.y, place.z, eye.width);
    out.wide.set(side.x, side.y, side.z, disc.narrow / (pixel * away));
    out.narrow.set(lean.x, lean.y, lean.z, 0.f);
    out.light.set(eye.light.x * light, eye.light.y * light, eye.light.z * light, 0.f);
    std::fill(std::begin(out.lamps), std::end(out.lamps), 0u);
    return true;
}
} // namespace xray::render::retro
