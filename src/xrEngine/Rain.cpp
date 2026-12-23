#include "stdafx.h"

#include "Rain.h"
#include "da_climate.h"
#include "IGame_Persistent.h"
#include "Environment.h"
#include "da_snow_field.h"

#include "Render.h"
#include "IGame_Level.h"
#include "xrCDB/xr_area.h"
#include "xr_object.h"
#include "xrMaterialSystem/GameMtlLib.h"

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CEffect_Rain::CEffect_Rain()
{
    state = stIdle;
    rain_volume = 0.f;
    rain_volume_snd = 0.f;
    rain_exposure = 0.f;
    hemi_factor = 0.f;

    // Open sky until the probe says otherwise: a level that starts in the rain must not have
    // its first second silent while the rays come in.
    cover_factor = 1.f;
    cover_ray = 0;
    cover_lean = 0.f;
    cover_heading = 0.f;
    for (float& r : cover_range)
        r = -1.f;
    for (s32& m : cover_mtl)
        m = -1;
    for (bool& open : cover_open)
        open = true;

    snd_Ambient.create("ambient" DELIMITER "rain", st_Effect, sg_Undefined);
}

CEffect_Rain::~CEffect_Rain()
{
    snd_Ambient.destroy();
    rain_volume = 0.f;
    rain_volume_snd = 0.f;
    rain_exposure = 0.f;
}

void CEffect_Rain::InvalidateState()
{
    state = stIdle;
    rain_volume = 0.f;
    rain_volume_snd = 0.f;
    rain_exposure = 0.f;
    hemi_factor = 0.f;
    snd_Ambient.stop();

    cover_factor = 1.f;
    cover_ray = 0;
    cover_lean = 0.f;
    cover_heading = 0.f;
    for (float& r : cover_range)
        r = -1.f;
    for (s32& m : cover_mtl)
        m = -1;
    for (bool& open : cover_open)
        open = true;
}

// What the rain goes through. A tree crown, a bush, an occluder, a kill volume, an invisible
// wall: every one of them is PASSABLE in the game's own material terms - a bullet does not stop
// there - and neither does a drop. Water is passable too and stays a landing, because a drop
// that reaches it rings it. No material is named here; the flag is the game's, so a mod's own
// foliage answers the same way as the stock poplar whose crown is a "bush".
static bool da_rain_passes(s32 mtl)
{
    if (mtl < 0 || mtl >= s32(GMLib.CountMaterial()))
        return false;
    const SGameMtl* m = GMLib.GetMaterialByIdx(u16(mtl));
    return m && m->Flags.test(SGameMtl::flPassable) && !m->Flags.test(SGameMtl::flLiquid);
}

// Through foliage the ray carries on from the far side: what stopped it is no surface the water lands on. (A player next
// to a poplar in a storm stands in the rain, whichever way the wind leans the probe.)
bool CEffect_Rain::RayPickThrough(const Fvector& s, const Fvector& d, float& range, collide::rq_target tgt,
    Fvector& normal, s32& material, IGameObject* ignore)
{
    normal.set(0.f, 1.f, 0.f);
    material = -1;
    IGameObject* E = ignore;
    Fvector from = s;
    float left = range, gone = 0.f;
    // A crown is one hull and a copse is several; past this many the column counts as open.
    for (int pass = 0; pass < 4; ++pass)
    {
        collide::rq_result RQ;
        if (!g_pWorld->ObjectSpace.RayPick(from, d, left, tgt, RQ, E))
            return false;

        // A dynamic object reports a bone, not a triangle, and has no cheap normal - a crown on
        // an NPC's shoulder keeps the world-up default.
        if (!RQ.O)
        {
            const CDB::TRI* T = g_pWorld->ObjectSpace.GetStaticTris() + RQ.element;
            const Fvector* V = g_pWorld->ObjectSpace.GetStaticVerts();
            normal.mknormal(V[T->verts[0]], V[T->verts[1]], V[T->verts[2]]);
            // Winding is the level compiler's business, not ours: the face the ray met is the one
            // turned toward it.
            if (normal.dotproduct(d) > 0.f)
                normal.invert();
            material = s32(T->material);

            if (da_rain_passes(material))
            {
                // Carry on from just past the face the water does not land on.
                const float step = RQ.range + 0.05f;
                gone += step;
                left -= step;
                if (left <= 0.f)
                    return false;
                from.mad(from, d, step);
                normal.set(0.f, 1.f, 0.f);
                material = -1;
                continue;
            }
        }
        range = gone + RQ.range;
        return true;
    }
    return false;
}

// The sky-cover probe.
//
// The stock oracle was the view entity's LIGHTING hemi-cube. It is accumulated from every lamp
// and campfire nearby as well as from the sky, and it only re-traces when the player moves -
// once you stand still it holds whatever it had for sixteen to thirty-three seconds. So the
// rain grew louder in a lit bunker, went quiet outdoors at night, and froze the moment you
// stepped into a doorway.
//
// This asks the question the rain actually has: can water reach me from the sky, along the path
// it takes. Five static rays up the fall axis, one per frame, round robin - five a second beats
// twenty-six every half minute for an answer that changes when you walk through a door.
void CEffect_Rain::CoverTick(float dt)
{
    if (!g_pWorld)
        return;

    const env::WindFrame& air = env::frame().wind;
    const float wind_ms = air.SpeedMs() * (0.55f + 0.45f * air.gust);
    float slant = atanf(wind_ms / da_rain::fall_ms);
    clamp(slant, 0.f, da_rain::cover_slant);
    const float sl = _sin(slant), cl = _cos(slant);
    // The fall axis reversed: where the drops come FROM, leaned less than the drops are.
    Fvector sky;
    sky.set(-_sin(air.dir) * sl, cl, -_cos(air.dir) * sl);

    Fvector start = Device.vCameraPosition;
    start.y += 0.2f;

    const u32 idx = cover_ray % da_rain::cover_rays;
    Fvector dir = sky;
    if (idx)
    {
        // Four rays spread off the axis so a doorway, an archway or a window reads as partial
        // cover instead of a hard on/off.
        Fvector a, b;
        Fvector::generate_orthonormal_basis(sky, a, b);
        const float ang = PI_DIV_2 * float(idx - 1);
        Fvector off;
        off.set(0.f, 0.f, 0.f);
        off.mad(a, _cos(ang));
        off.mad(b, _sin(ang));
        dir.mad(sky, off, da_rain::cover_spread);
        dir.normalize_safe(sky);
    }

    // Foliage is no roof: the ray goes on through it.
    float reach = da_rain::cover_range;
    Fvector n;
    s32 mtl = -1;
    const bool blocked = RayPickThrough(start, dir, reach, collide::rqtStatic, n, mtl, g_pWorld->CurrentViewEntity());
    cover_open[idx] = !blocked;
    cover_range[idx] = blocked ? reach : -1.f;
    cover_mtl[idx] = blocked ? mtl : -1;
    cover_lean = slant;
    cover_heading = air.dir;
    cover_ray++;

    // The axis itself counts double - that is the direction the water actually arrives from.
    float open = cover_open[0] ? 2.f : 0.f;
    for (int i = 1; i < da_rain::cover_rays; ++i)
        open += cover_open[i] ? 1.f : 0.f;
    const float target = open / float(da_rain::cover_rays + 1);

    float t = dt;
    clamp(t, 0.001f, 1.0f);
    cover_factor = cover_factor * (1.0f - t) + target * t;
}

// The lighting hemi-cube of the view entity, exactly as the stock rain read it: the maximum
// over the five upper faces, smoothed with a one-pole on the frame time. It is a bad cover
// oracle - every lamp and campfire feeds it, and it only re-traces when the player moves - so
// nothing in the engine uses it any more. It survives because level.get_rain_volume() is a
// shipped script export whose consumers were tuned against it; see rain_volume in Rain.h.
void CEffect_Rain::HemiTick(float dt)
{
    IGameObject* E = g_pWorld->CurrentViewEntity();
    if (!E || !E->renderable_ROS())
        return;

    const float* hemi_cube = E->renderable_ROS()->get_luminocity_hemi_cube();
    float hemi_val = _max(hemi_cube[0], hemi_cube[1]);
    hemi_val = _max(hemi_val, hemi_cube[2]);
    hemi_val = _max(hemi_val, hemi_cube[3]);
    hemi_val = _max(hemi_val, hemi_cube[5]);
    clamp(hemi_val, 0.f, 1.f);

    float t = dt;
    clamp(t, 0.001f, 1.0f);
    hemi_factor = hemi_factor * (1.0f - t) + hemi_val * t;
}

void CEffect_Rain::OnFrame()
{
    if (!g_pWorld)
        return;

    const float factor = env::frame().weather.rain_density;

    if (factor >= EPS_L)
    {
        CoverTick(Device.fTimeDelta);
        HemiTick(Device.fTimeDelta);
    }

    switch (state)
    {
    case stIdle:
        if (factor < EPS_L)
            return;
        state = stWorking;
        snd_Ambient.play(nullptr, sm_Looped);
        snd_Ambient.set_position(Fvector().set(0, 0, 0));
        snd_Ambient.set_range(da_rain::source_offset, da_rain::source_offset * 2.f);
        break;
    case stWorking:
        if (factor < EPS_L)
        {
            state = stIdle;
            snd_Ambient.stop();
            rain_volume = 0.f;
            rain_volume_snd = 0.f;
            rain_exposure = 0.f;
            return;
        }
        break;
    }

    // The share of what falls that is water (da_precip): snow is silent and melts on the glass at a
    // fraction of the rate rain wets it.
    const float liquid = clampr(da_precip().liquid, 0.f, 1.f);

    // The rain at the head, for what the rain physically wets. Not gated on the sound: a bed
    // that has lost its feedback must not leave the visor dry.
    rain_exposure = clampr(factor * cover_factor * (liquid + da_rain::flake_visor_share * (1.f - liquid)), 0.f, 1.f);

    // ambient sound
    if (snd_Ambient._feedback())
    {
        const float cover_snd = da_rain::cover_snd_floor + (1.f - da_rain::cover_snd_floor) * cover_factor;
        rain_volume_snd = factor * cover_snd * liquid;
        clamp(rain_volume_snd, 0.f, 1.f);
        snd_Ambient.set_volume(rain_volume_snd);

        // The script-facing value keeps the daylight term the old one had, and the raw cover
        // with it - the floor above belongs to the ambient bed alone. Indoors it is strictly
        // lower (cover closes), outdoors in daylight it is unchanged, and at night it still
        // falls away - so no shipped script sees a storm it has never seen before.
        rain_volume = factor * cover_factor * hemi_factor;
        clamp(rain_volume, 0.f, 1.f);
    }
}

void CEffect_Rain::QaReport() const
{
    Msg("[qa] rain_state %s density %.3f drift %.3f liquid %.2f snow_rate %.3f | cover %.2f exposure %.2f",
        state == stWorking ? "working" : "idle", env::frame().weather.rain_density, da_rain_drift(), da_precip().liquid,
        da_precip().snow_rate, cover_factor, rain_exposure);
}

float da_rain_drift()
{
    if (!g_pGamePersistent || !da_climate_outdoors() || g_pGamePersistent->Environment().weather.EffectPlays())
        return 0.f;
    return da_rain::drift_density * clampr(da_climate_state().drift, 0.f, 1.f);
}
