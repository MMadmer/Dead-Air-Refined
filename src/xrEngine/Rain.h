// Rain.h: interface for the CRain class.
//
//////////////////////////////////////////////////////////////////////

#ifndef RainH
#define RainH
#pragma once

#include "RainSound.h"

#include "xrCDB/xr_collide_defs.h"
#include "xrCore/Tuning.h"

// What falls is heard, felt and answered for here; the sheet the player sees is the renderer's
// (Layers/Vulkan/Render/da_rain_sheet.h, docs/dead-air/WEATHER.md).
namespace da_rain
{
// The sky-cover probe: the rays from the eye, the first of them along the fall of the drops.
constexpr int cover_rays = 5;

// configs\engine\rain.ltx
struct Rain
{
    float fall_ms;
    Fvector2 cover_wind;
    float cover_slant, cover_spread, cover_range, cover_above, cover_axis;
    u32 crowns;
    float crown_step;
    float flake_visor_share, drift_density;

    void Read(const Tuning::Section& in)
    {
        in(fall_ms, "fall_speed", EPS);
        in(cover_wind, "cover_wind");
        in(cover_slant, "cover_slant", 0.f, 90.f);
        in(cover_spread, "cover_spread");
        in(cover_range, "cover_range", 0.f);
        in(cover_above, "cover_above");
        in(cover_axis, "cover_axis", 0.f);
        in(crowns, "crowns", 1);
        in(crown_step, "crown_step", EPS);
        in(flake_visor_share, "flake_visor_share");
        in(drift_density, "drift_density");
    }
};
inline const Tuning::Table<Rain> g_rain{"engine_rain"};

// How open a place is, 0..1, by the light on an object there: the brightest face of its hemisphere cube (+X, +Y, +Z, -X,
// -Y, -Z), but for the one lit from below. The light is of the sky by rays and of the lamps round it, not of the hour.
float openness_by_light(const float* hemi_cube);
} // namespace da_rain

// The sheet density blowing snow adds (0 while the climate is off or a weather effect plays).
float da_rain_drift();

class IGameObject;

class CEffect_Rain
{
    enum States
    {
        stIdle = 0,
        stWorking
    };

private:
    States state;

    // Sounds
    CRainSound m_sound;
    // What actually arrives at the head: density x sky cover, and nothing else. For anything that
    // is physically wetted by the rain, as the visor is. Kept every frame the rain runs, not only
    // while the ambient bed has feedback.
    float rain_exposure;

    // Sky cover at the eye: how much of the sky the rain can actually arrive from. Measured by
    // a round-robin of static rays, one per frame (see CoverTick).
    float cover_factor;
    u32 cover_ray;
    bool cover_open[da_rain::cover_rays];
    // What a blocked ray met - how far up, and which game material - and the axis the probe was
    // cast along, kept for qa_visor_state: a cover that flickers is diagnosed here or nowhere.
    float cover_range[da_rain::cover_rays];
    s32 cover_mtl[da_rain::cover_rays];
    float cover_lean;
    float cover_heading;

    void CoverTick(float dt);

public:
    CEffect_Rain();
    ~CEffect_Rain();

    // The rain's own ray: through everything the water goes through (foliage, occluders, kill
    // volumes - every passable material but water) to the first surface it lands on. Whether a
    // place is under a roof is no question for a ray: env::frame().UnderSky.
    static bool RayPickThrough(const Fvector& s, const Fvector& d, float& range, collide::rq_target tgt,
        Fvector& normal, s32& material, IGameObject* ignore);

    // level.get_rain_volume(): how open the place of the view entity is, in any weather; 0 where there is none. The
    // scripts of the game choose the loops of the wind, the fog and the strength of a fallout by it.
    float GetVolume() const;
    float GetExposure() const { return rain_exposure; }
    // qa_rain_state: what falls and how much of it the head gets.
    void QaReport() const;
    float GetCover() const { return cover_factor; }
    struct CoverRay
    {
        bool open;
        float range;
        s32 mtl;
    };
    CoverRay GetCoverRay(int i) const { return {cover_open[i], cover_range[i], cover_mtl[i]}; }
    float GetCoverLean() const { return cover_lean; }
    float GetCoverHeading() const { return cover_heading; }
    void OnFrame();
    void InvalidateState();
};

#endif // RainH
