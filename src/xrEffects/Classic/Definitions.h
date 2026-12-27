// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The effects and the groups of particles.xr and of the loose .pe and .pg files, as they lie in them.
#pragma once

#include "xrCore/xrCore.h"

#include <map>
#include <span>
#include <string>
#include <vector>

class CInifile;

namespace effects::classic
{
struct Sprite
{
    std::string name;
    enum : u32
    {
        drawn = 1 << 0,
        framed = 1 << 10,
        animated = 1 << 11,
        random_frame = 1 << 12,
        random_way = 1 << 13,
        time_limit = 1 << 14,
        along_path = 1 << 15,
        collides = 1 << 16,
        ends_at_walls = 1 << 17,
        velocity_scale = 1 << 18,
        hits_objects = 1 << 19,
        in_plane = 1 << 20,
        faces_way = 1 << 21,
        culled = 1 << 22,
        culled_from_front = 1 << 23,
    };
    u32 flags = 0;
    u32 most = 0;
    std::vector<std::byte> actions;
    std::string shader, texture;
    Fvector2 frame_size{32.f / 256.f, 64.f / 128.f};
    s32 frame_columns = 8, frame_count = 16;
    float frame_speed = 24;
    float limit = 0;
    float keeps = 1, returns = 0, least2 = 0; // of a velocity at a wall
    Fvector scale{};
    Fvector still{-PI_DIV_2, 0, 0};           // how one is turned that does not move

    float wind = 0;    // the share of it they drift in
    float bends = 1;   // how strongly hot air bends the picture behind it, of what the sprites themselves say
    std::string fluid; // the simulated fire that stands in place of the sprites; "off" for nothing at all

    bool has(const u32 all) const { return (flags & all) == all; }
};

struct Group
{
    struct Item
    {
        std::string effect, along_with, at_birth, at_death; // what is played, and what each of its particles plays
        float from = 0, till = 0;
        enum : u32
        {
            stops_softly = 1 << 0,
            plays_along = 1 << 1,
            enabled = 1 << 2,
            plays_again = 1 << 4,
            plays_at_birth = 1 << 5,
            plays_at_death = 1 << 6,
        };
        u32 flags = 0;
    };

    std::string name;
    float limit = 0;
    std::vector<Item> items;
};

// A preset of dead_air_x64_fire.ltx: a fire of cells that stands in place of the sprites.
struct Fluid
{
    bool blast = false;
    std::map<std::string, float, std::less<>> numbers;

    float number(const std::string_view key, const float otherwise) const
    {
        const auto found = numbers.find(key);
        return found == numbers.end() ? otherwise : found->second;
    }
    float duration() const { return std::max(number("blast_duration", 2.6f), 0.3f); } // of a blast
};

class Definitions
{
    std::map<std::string, Sprite, std::less<>> m_sprites;
    std::map<std::string, Group, std::less<>> m_groups;
    std::map<std::string, Fluid, std::less<>> m_fluids;
    std::vector<std::string> m_left_out;

    bool loops(const Sprite& sprite) const;

public:
    // Of the whole particles.xr. False when it is of a version nobody knows.
    bool load(IReader& file);
    // Of one .pe or .pg file; what is wrong with it is said in `why`.
    bool load_sprite(std::string name, const CInifile& file, std::string& why);
    bool load_group(std::string name, const CInifile& file, std::string& why);

    void add(Sprite sprite);

    // [particle_wind]: who drifts in the wind and how much.
    void resolve_wind(const CInifile& rules);
    // [shader_fire] and its kin: what is drawn as a simulated fire.
    void resolve_fluids(const CInifile& rules);
    // Names that nobody has go out of the groups, each with a line.
    void check_groups();

    const Sprite* sprite(std::string_view name) const;
    const Group* group(std::string_view name) const;
    const Fluid* fluid(std::string_view name) const;
    // Seconds until it ends by itself; below zero when it does not.
    float limit(std::string_view name) const;
    // Effects that no group plays any more, on their own or from a particle; all others are played again.
    void leave_out(std::vector<std::string> names) { m_left_out = std::move(names); }
    bool is_left_out(std::string_view name) const;
    // Of all of both.
    std::vector<std::string> names() const;
    // Each shader with its texture once.
    std::vector<std::pair<std::string, std::string>> materials() const;
    size_t sprites() const { return m_sprites.size(); }
    size_t groups() const { return m_groups.size(); }
};

// The same effect in the language of effects. `local`: its particles move with it. What cannot be said of it is in `why`.
std::string written(const Definitions& definitions, std::string_view name, bool local, std::string& why);
} // namespace effects::classic
