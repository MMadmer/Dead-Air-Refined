// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "SoundAcoustics.h"
#include "SoundMesh.h"

#include "Common/Noncopyable.hpp"
#include "xrCommon/xr_smart_pointers.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/Tuning.h"

#include <span>

class IReader;
struct SoundObstacle;

// configs\engine\sound_walls.ltx
struct SoundOpenPlaceData
{
    float above;

    void Read(const Tuning::Section& in) { in(above, "above"); }
};
inline const Tuning::Table<SoundOpenPlaceData> g_sound_open_place{"engine_sound_open_place"};

// The level as a sound meets it: its walls with what each of them lets through and swallows. Asked by rays, from any
// thread while nobody changes it; an answer allocates nothing.
class SoundGeometry final : Noncopyable
{
public:
    // A surface by its material: the shares of the energy it swallows, scatters and lets through.
    struct Surface
    {
        SoundBands absorption;
        SoundBands loss; // what passes a sheet of it lacks, in decibels
        float scattering{};
        bool passes{}; // is nothing to a sound
    };

    struct Crossing
    {
        SoundBands loss; // decibels, as the game's constants of the walls leave them
        SoundBands whole; // what the walls take by themselves
        float first{}, last{}; // where along the way
        bool blocked{};
    };

    struct Hit
    {
        float range{};
        Fvector normal{}; // towards where the ray came from
        const Surface* surface{};
    };

    SoundGeometry();
    ~SoundGeometry();

    void set_walls(const CDB::MODEL* walls);
    // The sheets a level's author has drawn to muffle what is heard across them.
    void set_veils(IReader* file);
    // What moves and stands in the way: doors, cars. All of them within `reach` metres of a place, of which the nearest
    // are looked at.
    void set_obstacles(std::span<const SoundObstacle> obstacles, const Fvector& around, float reach);

    [[nodiscard]] explicit operator bool() const { return m_walls || m_veils || !m_obstacles.empty(); }
    // Another number after every change of the walls and after every move of what stands among them: not after one of the
    // listener, who sees others of them from another place.
    [[nodiscard]] u32 state() const;
    // The level lies under a sky, not under the ground.
    [[nodiscard]] bool has_sky() const { return m_has_sky; }
    // The share of it that is open over a place.
    [[nodiscard]] float sky_over(const Fvector& at) const;
    // The share of a sound's volume that the author's sheets leave on a way of `length` metres.
    [[nodiscard]] float veiled(const Fvector& from, const Fvector& way, float length) const;

    // What all that stands between two points takes together.
    [[nodiscard]] Crossing cross(const Fvector& from, const Fvector& to) const;
    // Nothing stands between them.
    [[nodiscard]] bool clear(const Fvector& from, const Fvector& to) const;
    [[nodiscard]] bool nearest(const Fvector& from, const Fvector& direction, float range, Hit& hit) const;

private:
    struct Pose
    {
        Fvector centre, right, ahead;
    };
    struct Obstacle
    {
        u32 thing;
        float distance; // of its centre to the place it was asked round
        Fvector centre, axes[3], half;
        float radius;
        const Surface* surface;
        Pose counted; // where it stood when a move of it was one last

        // Where a way goes in and out; false when it does not, or when one of its ends is inside.
        [[nodiscard]] bool stands(const Fvector& from, const Fvector& way, float length, float& in, float& out) const;
    };

    const CDB::MODEL* m_walls{};
    bool m_has_sky{};
    xr_vector<Obstacle> m_obstacles; // by the things' numbers
    xr_vector<Obstacle> m_told;      // while they are taken in
    u32 m_moved{};
    sound_mesh::Owned m_veils;
    xr_vector<Surface> m_surfaces; // by the material's number, one more for a number out of the list

    [[nodiscard]] bool find_sky() const;
    [[nodiscard]] const Surface& surface(u32 material) const
    {
        return m_surfaces[std::min(size_t(material), m_surfaces.size() - 1)];
    }
};
