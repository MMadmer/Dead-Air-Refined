// Rain.h: interface for the CRain class.
//
//////////////////////////////////////////////////////////////////////

#ifndef RainH
#define RainH
#pragma once

#include "xrCDB/xr_collide_defs.h"

// What falls is heard, felt and answered for here; the sheet the player sees is the renderer's
// (Layers/Vulkan/Render/da_rain_sheet.h, docs/dead-air/WEATHER.md).
namespace da_rain
{
// How high over the eye the rain is born, metres.
constexpr float source_offset = 40.f;
// A large drop reaches ~9 m/s terminal velocity - the denominator of the wind slant.
constexpr float fall_ms = 9.0f;

// What is left of the rain bed under full cover. Rain on the roof over your head, and on the
// ground a step away through the doorway, is not silence - and a shop on the marsh with
// barely a wall to it went completely quiet on the threshold. Only the SOUND takes this
// floor: what the rain wets, what it draws and what level.get_rain_volume() answers still
// stop dead under a roof.
constexpr float cover_snd_floor = 0.30f;

// Sky-cover probe: rays, their reach, and the share of the weight the fall axis itself carries.
constexpr int cover_rays = 5;
// The shelter test is a question about what is OVERHEAD, and it is answered by rays that stay
// overhead. Its axis leans with the wind like the drops do, but never past this; the four rays
// round it sit this far off it; and they reach this far. At the old thirty metres with the axis
// at the drops' own slant and
// the ring thirty-five degrees round it, the lowest ray left the eye ten degrees above the
// horizon and the rest not much higher, and on open marsh in a storm every one of the five found
// a fence, a tree or a rise in the ground within range: the cover went to zero in ten seconds,
// and with it the rain's own sound, the radiation the scripts take from it, and the water on the
// visor - which dried while it poured.
//
// The range is what a roof may BE, not what may be nearby, and the angles are what keep the two
// apart: the axis is within thirty degrees of straight up and so reaches seventeen metres of
// height, which clears a hangar or a factory bay; the ring is at most fifty-five degrees off
// vertical, so it passes eleven metres up by the time it is sixteen out, and a fence or a hedge
// across the yard goes under it. At twelve metres a tall roof read as open sky.
constexpr float cover_slant = deg2rad(30.f);
constexpr float cover_spread = 0.47f; // tan of ~25 degrees, as the off-axis mad below uses it
constexpr float cover_range = 20.f;

// A visor gets wet from snow too: the flakes melt on the glass, at this share of what rain would do.
constexpr float flake_visor_share = 0.3f;
constexpr float drift_density = 0.6f; // the sheet's density of a full drift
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
    ref_sound snd_Ambient;
    // What the ambient bed plays at: density x real sky cover. This is the corrected oracle.
    float rain_volume_snd;
    // What GetVolume() - i.e. the shipped level.get_rain_volume() Lua export - returns. It is
    // the sound volume with the OLD lighting-hemi term still folded in, on purpose: shipped
    // scripts turn this number into radiation damage (fallout_manager) and into campfire
    // dousing, and they were written against a value that dies at night. Cover alone would
    // make a night storm as radioactive as noon, which is a gameplay change nobody asked for.
    // The indoor half of the correction still lands, because cover multiplies it.
    float rain_volume;
    // What actually arrives at the head: density x sky cover, and nothing else. For anything that
    // is physically wetted by the rain - the visor - rather than tuned against the old export.
    // rain_volume dies at night by design, and a visor in a night storm was drying while it
    // poured; the drops came back for the length of a lightning flash, which lit the hemi, and
    // went again. Kept every frame the rain runs, not only while the ambient bed has feedback.
    float rain_exposure;

    // Sky cover at the eye: how much of the sky the rain can actually arrive from. Measured by
    // a round-robin of static rays, one per frame (see CoverTick).
    float cover_factor;
    // Smoothed lighting hemi-cube of the view entity, kept only to feed rain_volume above.
    // A member, not the old function-local static: that one survived a level change.
    float hemi_factor;
    u32 cover_ray;
    bool cover_open[da_rain::cover_rays];
    // What a blocked ray met - how far up, and which game material - and the axis the probe was
    // cast along, kept for qa_visor_state: a cover that flickers is diagnosed here or nowhere.
    float cover_range[da_rain::cover_rays];
    s32 cover_mtl[da_rain::cover_rays];
    float cover_lean;
    float cover_heading;

    void CoverTick(float dt);
    // The old lighting oracle, kept alive for the Lua export only. See rain_volume.
    void HemiTick(float dt);

public:
    CEffect_Rain();
    ~CEffect_Rain();

    // The rain's own ray: through everything the water goes through (foliage, occluders, kill
    // volumes - every passable material but water) to the first surface it lands on. Whether a
    // place is under a roof is no question for a ray: env::frame().UnderSky.
    static bool RayPickThrough(const Fvector& s, const Fvector& d, float& range, collide::rq_target tgt,
        Fvector& normal, s32& material, IGameObject* ignore);

    float GetVolume() { return rain_volume; }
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
