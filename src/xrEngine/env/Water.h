// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The water service: the level's water as its load measured it, the sea the wind raises on it, the rings and the wakes
// that run over it, the puddles, and where the eye is against all of that. The Zone has no ocean: a fetch of 5..500 m
// under 0..12 m/s of wind raises waves of a few centimetres, so none of this moves geometry - it is slope, roughness and
// optics.
#pragma once

#include "Wind.h"

#include "xrCore/_fbox.h"
#include "xrCore/_vector4.h"

namespace env
{
// What one water material does to light, linear sRGB. The colour is written nowhere: it comes out of Beer-Lambert over
// sigma_t and of what the column scatters back.
struct WaterProfile
{
    Fvector3 sigma_t{0.30f, 0.24f, 0.87f}; // extinction, 1/m
    Fvector3 body_r{0.018f, 0.029f, 0.012f}; // irradiance reflectance of the column
    float scum{}; // cover of the floating film, 0..1
    // How much open water the wind really has to work over, metres: a marsh is half a kilometre by its box and tens of
    // metres by the water between its reeds.
    float fetch_max{500.f};
    // Share of the slope the wind raises that is left by the vegetation and the backwaters: waves, detail and roughness.
    float wave_damp{1.f};
};

// One connected sheet of water: a level carries several, and each has its own fetch and depth.
struct WaterBody
{
    Fbox extent;
    float depth{1.5f};
};

// The answer of WaterMap::ColumnAt at one place, kept by whoever asks every frame from about the same spot: the level
// stands still, so within a few centimetres one ray serves.
struct WaterProbe
{
    Fvector at{};
    float surface{};
    bool open{}; // the water is the first thing above
    bool valid{};
};

// The water of a level, baked from its collision as it is loaded (Level_load.cpp) and never changed after that.
struct WaterMap
{
    // A square of texels over the level, z by rows.
    static constexpr int dim = 1024;
    struct Texel
    {
        float surface{};
        float bed{};
        float shore{}; // metres to the nearest bank, on both sides of it
        u8 mask{}; // 0: no water here
    };
    // Metres of standing water that a fill of 1 means (DA_PUDDLE_FILL_MAX in r3\da_puddles.h).
    static constexpr float fill_depth = .25f;
    // The classes of the water: standing 0, indoors - a cellar, a flooded storey: it never freezes -, running. The shaders
    // read them as 0, 0.5 and 1.
    static constexpr u8 class_indoor = 128;
    static constexpr u8 class_running = 255;

    static constexpr u32 max_bodies = 8;
    xr_vector<WaterBody> bodies; // the largest first
    xr_vector<Texel> texels;
    // Where the rain pools, 0..1 of fill_depth, and the class of the water, each as long as the texels.
    xr_vector<float> fill;
    xr_vector<u8> flow;
    Fbox bounds; // square: metres to a texel are one number
    Fvector2 inv_extent{};
    float texel{1.f};
    u32 revision{}; // another number for every level; 0 without one

    bool Valid() const { return !texels.empty(); }
    bool HasWater() const { return !bodies.empty(); }

    // The texel a point falls into, nearest; negative off the map.
    int TexelAt(const Fvector& p) const;
    // Whether there is water over or under a point, and its surface and bed there.
    bool At(const Fvector& p, float& surface, float& bed) const;
    float SurfaceAt(const Fvector& p) const; // -flt_max without water
    float ShoreDistance(const Fvector& p) const; // -flt_max off the map
    bool FlowingAt(const Fvector& p) const;
    // How deep the rain would stand, 0..1 of fill_depth: bilinear, as the shader's sampler reads it.
    float FillAt(const Fvector& p) const;
    // Ice on the water, 0..1, by the season's keys: what water.ps draws (da_water_ice). 0 without water or ice.
    float IceAt(const Fvector& p) const;
    // Whether the point itself is in the water. The map holds the highest sheet over a texel, so it says "water" in a
    // cellar under a pond too: this asks one ray up from the point whether the water is the first thing above it. The
    // surface is the one that ray met.
    bool ColumnAt(const Fvector& p, float& surface, float& bed, WaterProbe* memo = nullptr) const;
};
inline const WaterMap no_water{};

// The water as one frame has it (EnvironmentFrame::water).
struct WaterFrame
{
    // The level's, replaced only as a level is loaded or left.
    const WaterMap* map{&no_water};

    // The level's two materials: a clear stream and a green pool may lie side by side, each surface says which it is.
    WaterProfile profile[2];

    // The eight waves of the sea, a row each: heading in the world's XZ (radians), wavenumber (1/m), amplitude (m), phase.
    Fmatrix wave[2]{};
    // Significant height (m), peak wavelength (m), mean square slope (Cox-Munk), the 10 m wind that raised it (m/s).
    Fvector4 sea{};
    // Mean depth (m) of the body nearest to the eye, the fetch used (m), 0, how many of the waves live.
    Fvector4 body{};

    // The impacts, a row each, the live ones first: pos = (x, y, z, reach), par = (strength, ring radius, 1 for a drain,
    // radius of the dimple the ripple field digs for it).
    static constexpr u32 max_hits = 8;
    Fmatrix hit_pos[2]{};
    Fmatrix hit_par[2]{};
    u32 hits{};

    // What wades, a row each foot: pos = (x, y, z, radius), par = (strength, velocity x, velocity z, 0).
    static constexpr u32 max_wakes = 8;
    Fmatrix wake_pos[2]{};
    Fmatrix wake_par[2]{};
    u32 wakes{};

    // The square of water round the eye whose ripples are simulated, metres, and the absorbing band inside its rim: a wave
    // dies out over it and every reader lets go of the field over it.
    static constexpr float ripple_size = 32.f;
    static constexpr float ripple_edge = 4.f;
    // Its centre (x, z), its size (0 without the simulation), 1 / texels.
    Fvector4 ripple_window{};
    // How fast the ring of an impact runs past the window's edge: the group speed of the half-metre waves that lead it.
    float ripple_speed{0.6f};

    // The eye under water: how deep, 0 above it, and the surface over it.
    float eye_depth{};
    float eye_surface{};

    // The share of the ground the puddles take as the renderer draws them, 0..1 (Feedback).
    float puddle_size{};
    // How much of a puddle the open ground holds at a point (EnvironmentFrame::PuddleAt). standing: GroundWet::pool there.
    float PuddleAt(const Fvector& pos, float ground_ny, float standing) const;
};

class Water
{
public:
    Water();

    // The materials of a level (dead_air_x64_water.ltx).
    void LoadProfiles(const shared_str& level);
    void ReadProfiles(const CInifile& ini, const shared_str& level);
    // The water of a level that is loaded, and of one that is left. (The map is filled in off to the side and handed over
    // whole; bounds, texels, bodies, fill and flow are the baker's, the rest is worked out here.)
    void SetMap(WaterMap&& map);
    void Reset();

    void Update(const WindFrame& wind, float rain_density, float delta);
    const WaterFrame& State() const { return m_now; }

    // A ring runs out from an impact, as far as the radius; a blast throws the water out of a puddle, which seeps back.
    void Ring(const Fvector& pos, float radius) { Hit(pos, radius, false); }
    void Drain(const Fvector& pos, float radius) { Hit(pos, radius, true); }
    // A foot moves through the water here, said every frame; the id is the foot's.
    void Wake(const Fvector& pos, float radius, float strength, const Fvector2& velocity, u32 id);

private:
    struct Impact
    {
        Fvector pos{};
        float radius{};
        float birth{};
        float amplitude{}; // as packed last: what the eye still sees of it
        float crater{}; // the dimple the ripple field digs; 0 when it did not see the ring born
        bool drain{};
        bool used{};
    };
    struct Wader
    {
        Fvector pos{};
        float radius{};
        float strength{};
        Fvector2 velocity{};
        float touched{};
        u32 id{};
        bool used{};
    };

    void Hit(const Fvector& pos, float radius, bool drain);
    void PackHits(float rain_density);
    void PackWakes();
    void Sea(const WindFrame& wind, float delta);
    void Seed(float heading, float wavelength, float slope, float time);
    void Eye();

    WaterMap m_map;
    WaterFrame m_now;
    Impact m_hits[WaterFrame::max_hits];
    Wader m_wakes[WaterFrame::max_wakes];
    WaterProbe m_eye;

    float m_wind{-1.f}; // the wind over three seconds; negative before the first
    float m_wind_time{}; // the wind's clock last frame: it jumps back as the wind starts anew
    float m_depth{1.5f};
    // The state the waves are drawn from, and their angular frequencies.
    float m_seed_wind{-1.f};
    float m_seed_heading{};
    float m_omega[8]{};
};
} // namespace env
