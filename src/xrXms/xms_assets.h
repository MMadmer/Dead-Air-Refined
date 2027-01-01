// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// XMS asset descriptions - what a module says about its own textures, sounds and models in plain
// Lua data beside the game's containers: gamedata\textures\**\*.texasset beside <name>.dds,
// gamedata\sounds\**\*.sndasset beside <name>.ogg, gamedata\meshes\**\*.meshasset beside
// <name>.ogf, what several sounds make together, gamedata\sounds\**\*.sndevent, and what a module changes
// in the mix of them all, gamedata\sounds\**\*.sndmix. Read once when
// the modules are mounted; the texture descriptions, the sound sources and the model pool apply them
// over what their own files say, and a thing of the game asks for the event of its sound's name.
// Contract: docs/dead-air/MODDING.md, "A module's models, textures and sounds".

#include "xrCore/xrCore.h"
#include "xrCore/FileLayers.h"
#include "xrCommon/xr_map.h"
#include "xrCommon/xr_vector.h"

#include <optional>

namespace XMS::Assets
{
// A key the description leaves out is the game file's: each part says whether it was stated.
struct Texture
{
    xr_string file; // <module>\<path inside it>, for the log
    bool described{true}; // false for `use` ui, cube and bump: the game describes no such texture
    s8 bump{-1}; // -1 unstated, 0 none, 1 a bump pair
    xr_string bump_name; // the bump map's name when bump_named; else <name>_bump
    bool bump_named{false}; // the description names it - an empty name is a bump map of no name
    bool parallax{false};
    s8 detail{-1}; // -1 unstated, 0 none, 1 a detail texture
    xr_string detail_name;
    float detail_scale{1.f};
    bool detail_diffuse{true}, detail_bump{false};
    bool has_material{false};
    float material{0.f}; // what a .thm gives: the lighting pair's index plus the weight towards the next
};

struct Sound
{
    xr_string file;
    bool has_min{false}, has_max{false}, has_volume{false}, has_ai{false}, has_type{false};
    float min_distance{}, max_distance{}, volume{1.f}, ai_distance{};
    xr_vector<xr_string> type; // the game's sound type words, ORed
    bool copyrighted{false};   // not played while the streamer mode is on
    xr_string streamer;        // the sound that plays in its place then, the game's name; empty for none
    xr_string rule;            // of the table of the rules; empty: as the table says by its name and type
    xr_string bus;             // of the table of the mix; empty: the rule's
};

// What a module changes in the mix and adds to it, as lines of the game's own table of the mix (xrSound/SoundMixTable.h),
// which alone says what the words mean.
struct SoundMix
{
    struct Row
    {
        xr_string list; // of [mix] that names it: buses, ducking, states, limits
        xr_string name;
        xr_string section;
        xr_vector<std::pair<xr_string, xr_string>> lines;
    };
    xr_string file;
    xr_vector<Row> rows;
};

// Recordings that follow what a thing does: loops laid over one another by its numbers - an engine's turns, its load -
// and sounds of its moments. xrSound/SoundEvent.h plays one.
struct SoundEvent
{
    // A value by one of the numbers: straight from point to point, and beyond them the outermost.
    struct Curve
    {
        xr_string by;
        xr_vector<Fvector2> points; // by the number, one at least
    };
    // Comes in while the number goes from in.x to in.y and goes out from out.x to out.y, as loud as whatever takes over
    // over the same stretch of it is quiet.
    struct Fade
    {
        xr_string by;
        Fvector2 in{-flt_max, -flt_max}, out{flt_max, flt_max};
    };
    // Each is multiplied by the others.
    struct Shape
    {
        xr_vector<Fade> fades;
        xr_vector<Curve> gains, pitches;
        float gain{1.f}, pitch{1.f};
    };
    struct Layer
    {
        xr_string sound; // goes round and round
        Shape shape;
        bool random_start{false};
    };
    struct Moment
    {
        xr_string when;
        xr_vector<xr_string> sounds; // one of them, not the same twice running
        Shape shape;
        float vary_pitch{0.f}; // of its speed, up or down
        float vary_level{0.f}; // decibels, down
    };
    xr_string file;
    xr_string bus;
    float ai_distance{-1.f}; // metres; below zero as its sounds say
    float min_distance{-1.f}, max_distance{-1.f};
    std::optional<float> settles;    // seconds to 63 % of a change of a number; none: as the game's table has it
    xr_map<xr_string, float> settle; // of those that have a time of their own
    [[nodiscard]] float Settles(const xr_string& number) const;
    xr_vector<Layer> layers;
    xr_vector<Moment> moments;
};

struct Surface
{
    xr_string texture, shader; // empty: the model's own
};

struct Bone
{
    xr_string name;
    xr_string shape; // none, box, sphere, cylinder; empty: the model's own
    bool has_mass{false};
    float mass{0.f};
    xr_string material;
};

using Animation = MotionChange;

struct Model
{
    xr_string file;
    xr_vector<Surface> surfaces; // by the model's order
    xr_vector<Bone> bones;
    xr_vector<Animation> animations;
    bool has_userdata{false};
    xr_string userdata;
};

// Finds and reads the descriptions of every enabled module; later modules win. Called once,
// when the modules are mounted.
void Build();

// By the game's name: the path under textures / sounds / meshes without the extension (any
// case, either slash). Null when no module describes it. An event has its name among the sounds.
const Sound* FindSound(pcstr name);
const SoundEvent* FindSoundEvent(pcstr name);
// In the order of the modules, a later one over an earlier one.
const xr_vector<SoundMix>& SoundMixes();
const Model* FindModel(pcstr name);

// The event of one file, whether a module has it or not.
bool ReadSoundEvent(pcstr path, SoundEvent& event);
bool ReadSoundMix(pcstr path, SoundMix& mix);

// Keyed by the game's name, lower case with back slashes.
const xr_map<xr_string, Texture>& Textures();
const xr_map<xr_string, Sound>& Sounds();

// The surface of a visual a model pool loads by `visual_name`: a model's own name when it has
// no children (`whole`), "<model>:<n>" for its n-th child. Null when it is not described.
const Surface* FindSurface(pcstr visual_name, bool whole, const Model** model = nullptr);
} // namespace XMS::Assets
