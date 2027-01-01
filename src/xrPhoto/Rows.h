// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the panel of the photo mode turns: every row is a number with its ends, its step and its words.
#pragma once

#include "xrCommon/xr_string.h"
#include "xrCore/_vector3d.h"

#include <span>

namespace photo
{
enum class Page : u8
{
    Camera,
    Focus,
    Light,
    Film,
    World,
    Scene,
    Lamps,
    Frame,
    Count
};

enum class Row : u8
{
    Lens, // millimetres, as on the 24 mm high film
    Roll,
    Speed,
    Walls,
    Home,

    Aperture,
    Focus,
    Blades,
    Fringes,

    Exposure,
    Contrast,
    Highlights,
    Shadows,
    Saturation,
    Warmth,
    Tint,
    Bloom,

    Film,
    FilmShare,
    Vignette,
    Grain,

    Pace,
    Moment,
    Hour,
    Weather,
    Fog,

    Player,
    Weapon,
    Pose,
    PoseMoment,
    Turn,
    Place,
    People,
    Monsters,

    Lamp,
    LampOn,
    LampBrightness,
    LampColour,
    LampRange,
    LampAngle,
    LampShadow,
    LampPlace,

    Aspect,
    Guides,
    Reset,

    Count
};

enum class Kind : u8
{
    Scale,
    Choice,
    Switch,
    Act
};

// How the number of a scale is written.
enum class Unit : u8
{
    None,
    Percent,
    Stops,
    Degrees,
    Millimetres,
    Metres,
    MetresASecond,
    Clock
};

struct Choice
{
    pcstr words; // the id of a string, or the text itself when it is the same in every language
    float value;
};

struct RowInfo
{
    Page page;
    pcstr id; // its caption is st_photo_<id>
    Kind kind;
    float usual{};
    float least{}, most{};
    u16 steps{};
    bool even{true}; // the steps are of one length; else each is of one share of the value
    Unit unit{};
    std::span<const Choice> choices{}; // empty for what the game lists

    [[nodiscard]] float At(float share) const;
    [[nodiscard]] float ShareOf(float value) const;
    // So many steps from there, on the marks of the scale.
    [[nodiscard]] float Stepped(float value, int by) const;
};

[[nodiscard]] const RowInfo& info(Row row);
// The light of a lamp by its row of colours.
[[nodiscard]] Fvector lamp_colour(float value);
[[nodiscard]] pcstr page_id(Page page);
// The number, with the sign its unit has in every language.
[[nodiscard]] xr_string written(float value, Unit unit);
// The id of the string with %s for the number; none: the number says it all.
[[nodiscard]] pcstr unit_words(Unit unit);
} // namespace photo
