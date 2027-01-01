// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What presses ground without snow (docs/dead-air/SNOW.md, "Prints in soft ground"): how the ground gives, by the game's
// material of it and by the rain it holds, and the frame's list of what pressed it, which the renderer stamps into its maps
// (da_prints.cpp). A print is told once, when it is made: nothing here remembers it.
#pragma once

#include "xrCommon/xr_vector.h"

#include <optional>
#include <string>

class CInifile;

namespace env::ground
{
// The slump of ground that does not say its own.
float usual_slump();

// How deep ground gives under a man who stands on one foot, metres: dry, and soaked through.
struct Softness
{
    float dry{};
    float soaked{};
    float slump{usual_slump()}; // the share of a print's radius its walls slide down over while it is dry: wide in loose sand

    [[nodiscard]] bool gives() const { return dry > 0.f || soaked > 0.f; }
    bool operator==(const Softness&) const = default;

    // `<dry>, <soaked>[, <slump>]` or `none`; nothing when the words are none of these.
    static std::optional<Softness> read(pcstr words);
};

// The grounds that take prints, by the names of the game's materials. What is not among them is hard.
class Softnesses
{
    struct Row
    {
        std::string material;
        Softness softness;
    };
    xr_vector<Row> m_rows;

public:
    Softnesses(); // those of [engine_ground_prints_soils]
    // The rows of [ground_prints] over them: `<material> = <softness>`.
    void read(const CInifile& config);
    // Of `materials\earth` or `earth`.
    [[nodiscard]] Softness of(pcstr material) const;
    void set(pcstr material, const Softness& softness);
};

// How much deeper than a man's foot a load goes: kilograms on the square metres they stand on.
float press_of(float mass, float area);
// The share of the ground that is not frozen, by the air's temperature.
float thawed(float celsius);

// The form of what pressed: what it leaves over its radius and along its axis.
enum class Form : u8
{
    Flat, // a sole, a wheel, a dragged thing: a floor with walls
    Boot, // the same from the heel to the toes, shallower under the arch
    Bowl, // a crater, a body that lies
};

struct Print
{
    Fvector2 from{}, to{}; // the axis of what pressed, world xz: a boot's from its heel to its toes, a wheel's its way
    float radius{};        // round the axis, metres
    float dry{}, soaked{}; // the depths of the ground there under this load, metres
    float slump{};
    Form form{};

    // For ground that holds this much rain (0..1) and is thawed so far.
    [[nodiscard]] float depth(float soak, float thaw) const;
    [[nodiscard]] float wall(float soak) const;
};

// Any thread; false when the frame has no room for more.
bool add(const Print& print);
// Those of the frame before: whole, and still until the next.
const xr_vector<Print>& prints();
void publish(); // once a frame
void forget(); // neither list is drawn: whoever made the prints is gone
} // namespace env::ground
