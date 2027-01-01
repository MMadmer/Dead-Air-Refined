// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The nearest of many moments. What a body is to do next is said in a few dozen numbers: where it was a moment ago and is to
// be soon, how fast it goes, how its feet stand and swing. The same is known of every moment of the clips it has, and the
// one that differs least is where to go on from. Nothing here knows of a game, and all of it may be called by jobs.
#pragma once

#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Animation/Gait.h"
#include "xrCore/Tuning.h"

#include <array>
#include <cfloat>
#include <span>

namespace pose_search
{
// A place on the ground: metres to the right and ahead, and where the body faces, radians to the right.
struct Ground
{
    float x{}, z{}, heading{};
};
// Where a body is that stood there and made this step.
Ground after(const Ground& from, const Ground& step);
// The step that leads from the one to the other; it turns by the shorter way.
Ground step_between(const Ground& from, const Ground& to);

constexpr u32 way_count = 5;
// configs\engine\motion_search.ltx. When the way is looked at, seconds from now, and what it weighs there.
struct WayAhead
{
    std::array<float, way_count> times, place_weights, turn_weights;

    void Read(const Tuning::Section& in)
    {
        // No farther than whoever asks goes over the way.
        in(times, "times", -1.f, 1.f);
        in(place_weights, "place_weights", 0.f, flt_max);
        in(turn_weights, "turn_weights", 0.f, flt_max);
    }
};
inline const Tuning::Table<WayAhead> g_way_ahead{"engine_motion_search_way"};

// In the space of the body: right, up, ahead. In the order it is compared in: the way tells most moments apart.
struct Moment
{
    std::array<Ground, way_count> way{}; // where the body is at the times of g_way_ahead
    float goes_right{}, goes_ahead{}; // metres a second
    std::array<Fvector, 2> feet{}; // the left one first
    std::array<Fvector, 2> feet_go{}; // about the body, metres a second
    std::array<float, 2> hands{}; // over the hips
    float spare{};
};
constexpr u32 columns = 32;
static_assert(sizeof(Moment) == columns * sizeof(float));

// The bones that are looked at, the left one first.
struct Bones
{
    u16 pelvis{BI_NONE};
    std::array<u16, 2> thighs{BI_NONE, BI_NONE}, feet{BI_NONE, BI_NONE}, hands{BI_NONE, BI_NONE};
};

// What a pose shows, in the space of the body.
struct Key
{
    std::array<Fvector, 2> feet{};
    std::array<float, 2> hands{}; // over the hips
    float hips{}; // over the lower foot
    float floor{}; // how high the lower foot is
    float faces{}; // where the hips face, radians to the right
};
// `body`: where the body stands in the space of the places. Of a hand the model has not nothing is told.
Key look(const Bones& bones, std::span<const Fmatrix> places, const Ground& body);

// A clip with what it shows at every key: of a loop, at those before it repeats.
struct Clip
{
    u32 motion{}; // the number its user knows it by
    float authored{1.f}; // seconds of it that pass in a second, by its file
    gait::Gait measured;
    xr_vector<Key> keys;

    // Where the body is at a moment of the clip, before its beginning and after its end too: it goes on as it went there.
    Ground place(float seconds) const;
    // How the body goes at a moment, metres a second as the clip is played by its file: over a fifth of a second.
    Ground goes(float seconds, const gait::Pace& pace = {}) const;
    Moment moment(u32 key, const gait::Pace& pace) const;
};

// What the clips of a way of going have in common, by those that are of it for certain.
struct Likeness
{
    float speed{}; // of the body, metres a second
    float least_hips{FLT_MAX}, most_hips{-FLT_MAX};
    float floor{}, faces{};
    bool known{};

    // The loop the body goes by.
    void goes_by(const Clip& loop);
    // How it stands before it goes and after.
    void stands_by(const Clip& clip);
};

// Some keys of a clip, and how the clip is made to go as fast as the body.
struct Stretch
{
    u32 from{}, to{}; // the last one left out
    gait::Pace pace;
};
// Where a clip that travels shows a body that goes like this one: it faces its way, holds itself as high, stands on the
// same floor over both of its feet and on the one as long as on the other, and its speed can be brought to that of the body.
xr_vector<Stretch> alike(const Clip& clip, const Likeness& like);

// The moments of many clips side by side.
class Table
{
public:
    static constexpr u32 nobody = u32(-1);

    // The moments of a part of a clip, key by key, from this key of it on.
    void add(u32 motion, u32 first_key, bool loops, std::span<const Moment> moments);
    // All of them are there: numbers of every kind are brought to one measure, by how much they differ here.
    void settle();

    u32 size() const { return u32(m_rows.size()); }
    // The row of a moment of a clip that plays. Nobody: the table has none, or the clip is about to run out.
    u32 row_of(u32 motion, float seconds) const;
    // It can be gone on from this row for a moment only.
    bool runs_out(u32 row) const;
    struct Place
    {
        u32 motion{};
        float seconds{};
    };
    Place place_of(u32 row) const;
    Moment moment_of(u32 row) const;

    struct Question
    {
        Moment wanted;
        u32 going{nobody}; // the row that plays
        bool changed{}; // another thing is wanted than before: what plays has no advantage
        std::span<const u32> played; // the rows of the last moments: there is no way back to them
    };
    struct Answer
    {
        u32 row{nobody}; // the one that plays when no other one is clearly better
        float cost{FLT_MAX}; // how far off it is, without what speaks for the one that plays
    };
    Answer search(const Question& question) const;
    // How far off a row is, by all of its numbers.
    float cost(const Moment& wanted, u32 row) const;

private:
    struct Row
    {
        std::array<float, columns> of{};
    };
    struct Part
    {
        u32 motion{}, first_key{};
        u32 first{}, count{}; // rows
        u32 open{}; // so many of them, from the first one on, may be begun from
        bool loops{};
    };

    xr_vector<Row> m_rows;
    xr_vector<Part> m_parts;
    std::array<float, columns> m_scale{};

    const Part& part_of(u32 row) const;
    bool scaled(const Moment& moment, Row& row) const;
};
} // namespace pose_search
