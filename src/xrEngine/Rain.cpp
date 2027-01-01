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
    rain_exposure = 0.f;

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

    m_sound.create();
}

CEffect_Rain::~CEffect_Rain()
{
    m_sound.destroy();
    rain_exposure = 0.f;
}

void CEffect_Rain::InvalidateState()
{
    state = stIdle;
    rain_exposure = 0.f;
    m_sound.stop();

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
    // A crown is one hull and a copse is several; past so many the column counts as open.
    for (u32 pass = 0; pass < da_rain::g_rain->crowns; ++pass)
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
            material = s32(T->face.material);

            if (da_rain_passes(material))
            {
                // Carry on from just past the face the water does not land on.
                const float step = RQ.range + da_rain::g_rain->crown_step;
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
// The light on the view entity (GetVolume) does not answer it: lamps and camp fires nearby light it
// as well as the sky, and foliage shades it, so the rain would grow louder in a lit bunker.
//
// This asks the question the rain actually has: can water reach me from the sky, along the path
// it takes. Five static rays up the fall axis, one per frame, round robin - five a second beats
// twenty-six every half minute for an answer that changes when you walk through a door.
void CEffect_Rain::CoverTick(float dt)
{
    if (!g_pWorld)
        return;

    const da_rain::Rain& law = *da_rain::g_rain;
    const env::WindFrame& air = env::frame().wind;
    const float wind_ms = air.SpeedMs() * (law.cover_wind.x + law.cover_wind.y * air.gust);
    float slant = atanf(wind_ms / law.fall_ms);
    clamp(slant, 0.f, deg2rad(law.cover_slant));
    const float sl = _sin(slant), cl = _cos(slant);
    // The fall axis reversed: where the drops come FROM, leaned less than the drops are.
    Fvector sky;
    sky.set(-_sin(air.dir) * sl, cl, -_cos(air.dir) * sl);

    Fvector start = Device.vCameraPosition;
    start.y += law.cover_above;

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
        dir.mad(sky, off, law.cover_spread);
        dir.normalize_safe(sky);
    }

    // Foliage is no roof: the ray goes on through it.
    float reach = law.cover_range;
    Fvector n;
    s32 mtl = -1;
    const bool blocked = RayPickThrough(start, dir, reach, collide::rqtStatic, n, mtl, g_pWorld->CurrentViewEntity());
    cover_open[idx] = !blocked;
    cover_range[idx] = blocked ? reach : -1.f;
    cover_mtl[idx] = blocked ? mtl : -1;
    cover_lean = slant;
    cover_heading = air.dir;
    cover_ray++;

    // The axis itself counts for more: that is the direction the water actually arrives from.
    float open = cover_open[0] ? law.cover_axis : 0.f;
    for (int i = 1; i < da_rain::cover_rays; ++i)
        open += cover_open[i] ? 1.f : 0.f;
    const float target = open / (float(da_rain::cover_rays - 1) + law.cover_axis);

    float t = dt;
    clamp(t, 0.001f, 1.0f);
    cover_factor = cover_factor * (1.0f - t) + target * t;
}

float da_rain::openness_by_light(const float* hemi_cube)
{
    return clampr(std::max({hemi_cube[0], hemi_cube[1], hemi_cube[2], hemi_cube[3], hemi_cube[5]}), 0.f, 1.f);
}

// The renderer brings the light of the view entity up to date with every frame it draws (R_dsgraph_structure).
float CEffect_Rain::GetVolume() const
{
    IGameObject* const viewer = g_pWorld ? g_pWorld->CurrentViewEntity() : nullptr;
    IRender_ObjectSpecific* const light = viewer ? viewer->renderable_ROS() : nullptr;
    return light ? da_rain::openness_by_light(light->get_luminocity_hemi_cube()) : 0.f;
}

void CEffect_Rain::OnFrame()
{
    if (!g_pWorld)
        return;

    const float factor = env::frame().weather.rain_density;

    if (factor >= EPS_L)
        CoverTick(Device.fTimeDelta);

    switch (state)
    {
    case stIdle:
        if (factor < EPS_L)
            return;
        state = stWorking;
        m_sound.play();
        break;
    case stWorking:
        if (factor < EPS_L)
        {
            state = stIdle;
            m_sound.stop();
            rain_exposure = 0.f;
            return;
        }
        break;
    }

    // The share of what falls that is water (da_precip): snow is silent and melts on the glass at a
    // fraction of the rate rain wets it.
    const float liquid = clampr(da_precip().liquid, 0.f, 1.f);

    // The rain at the head, for what the rain physically wets. Not gated on the sound: a rain
    // that is not heard must not leave the visor dry.
    rain_exposure = clampr(factor * cover_factor * (liquid + da_rain::g_rain->flake_visor_share * (1.f - liquid)), 0.f, 1.f);

    if (m_sound.plays())
        m_sound.update(clampr(factor * liquid, 0.f, 1.f));
}

void CEffect_Rain::QaReport() const
{
    Msg("[qa] rain_state %s density %.3f drift %.3f liquid %.2f snow_rate %.3f | cover %.2f exposure %.2f",
        state == stWorking ? "working" : "idle", env::frame().weather.rain_density, da_rain_drift(), da_precip().liquid,
        da_precip().snow_rate, cover_factor, rain_exposure);
}

float da_rain_drift()
{
    if (!g_pGamePersistent || !da_climate_outdoors() || env::services().weather.EffectRules())
        return 0.f;
    return da_rain::g_rain->drift_density * clampr(da_climate_state().drift, 0.f, 1.f);
}
