// LightTrack.cpp: implementation of the CROS_impl class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "LightTrack.h"
#include "Include/xrRender/RenderVisual.h"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_object.h"

#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"

namespace xray::render
{
struct ObjectLight
{
    float new_hemi, new_sun, above, untraced, sun_ray, sky_ray, moved;
    Fvector3 without_lamps;
    Ivector2 refresh_new, refresh_moving, refresh_still;
    float lamp_gain, lamp_loss, lamp_lowest, lamp_follow, lamp_over, moving_lamp, moving_lamp_share;

    void Read(const Tuning::Section& in)
    {
        in(new_hemi, "new_hemi");
        in(new_sun, "new_sun");
        in(above, "above");
        in(untraced, "untraced");
        in(sun_ray, "sun_ray", 0.1f);
        in(sky_ray, "sky_ray", 0.1f);
        in(moved, "moved");
        in(without_lamps, "without_lamps");
        in(refresh_new, "refresh_new", 1, 1000000);
        in(refresh_moving, "refresh_moving", 1, 1000000);
        in(refresh_still, "refresh_still", 1, 1000000);
        in(lamp_gain, "lamp_gain");
        in(lamp_loss, "lamp_loss");
        in(lamp_lowest, "lamp_lowest", -1000.f, 1.f);
        in(lamp_follow, "lamp_follow", 0.f, 1.f);
        in(lamp_over, "lamp_over", 0.01f);
        in(moving_lamp, "moving_lamp");
        in(moving_lamp_share, "moving_lamp_share");
    }
};
static const Tuning::Table<ObjectLight> g_object_light{"engine_object_light"};

struct ObjectWet
{
    float soak, dry, least_rain, drizzle, downpour;

    void Read(const Tuning::Section& in)
    {
        in(soak, "soak", 0.001f);
        in(dry, "dry", 0.001f);
        in(least_rain, "least_rain");
        in(drizzle, "drizzle");
        in(downpour, "downpour");
    }
};
static const Tuning::Table<ObjectWet> g_object_wet{"engine_object_light_wet"};

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////
CROS_impl::CROS_impl()
{
    approximate.set(0, 0, 0);
    dwFrame = u32(-1);
    shadow_recv_frame = u32(-1);
    shadow_recv_slot = -1;

    result_count = 0;
    result_iterator = 0;
    result_frame = u32(-1);
    result_sun = 0;
    hemi_value = hemi_smooth = g_object_light->new_hemi;
    sun_value = sun_smooth = g_object_light->new_sun;
    std::fill(std::begin(hemi_cube), std::end(hemi_cube), 0.f);
    std::fill(std::begin(hemi_cube_smooth), std::end(hemi_cube_smooth), 0.f);

    last_position.set(0.0f, 0.0f, 0.0f);
    ticks_to_update = 0;
    sky_rays_uptodate = 0;

    wet = 0.f;
    wet_time = -1.f;

    MODE = IRender_ObjectSpecific::TRACE_ALL;
}

void CROS_impl::add(light* source)
{
    // Search
    for (xr_vector<Item>::iterator I = track.begin(); I != track.end(); ++I)
        if (source == I->source)
        {
            I->frame_touched = Device.dwFrame;
            return;
        }

    // Register _new_
    track.push_back(Item());
    Item& L = track.back();
    L.frame_touched = Device.dwFrame;
    L.source = source;
    L.cache.verts[0].set(0, 0, 0);
    L.cache.verts[1].set(0, 0, 0);
    L.cache.verts[2].set(0, 0, 0);
    L.test = 0.f;
    L.energy = 0.f;
}

//////////////////////////////////////////////////////////////////////////

const float hdir[lt_hemisamples][3] = {
    {-0.26287f, 0.52573f, 0.80902f}, {0.27639f, 0.44721f, 0.85065f}, {-0.95106f, 0.00000f, 0.30902f},
    {-0.95106f, 0.00000f, -0.30902f}, {0.58779f, 0.00000f, -0.80902f}, {0.58779f, 0.00000f, 0.80902f},

    {-0.00000f, 0.00000f, 1.00000f}, {0.52573f, 0.85065f, 0.00000f}, {-0.26287f, 0.52573f, -0.80902f},
    {-0.42533f, 0.85065f, 0.30902f}, {0.95106f, 0.00000f, 0.30902f}, {0.95106f, 0.00000f, -0.30902f},

    {0.00000f, 1.00000f, 0.00000f}, {-0.58779f, 0.00000f, 0.80902f}, {-0.72361f, 0.44721f, 0.52573f},
    {-0.72361f, 0.44721f, -0.52573f}, {-0.58779f, 0.00000f, -0.80902f}, {0.16246f, 0.85065f, -0.50000f},

    {0.89443f, 0.44721f, 0.00000f}, {-0.85065f, 0.52573f, -0.00000f}, {0.16246f, 0.85065f, 0.50000f},
    {0.68819f, 0.52573f, -0.50000f}, {0.27639f, 0.44721f, -0.85065f}, {0.00000f, 0.00000f, -1.00000f},

    {-0.42533f, 0.85065f, -0.30902f}, {0.68819f, 0.52573f, 0.50000f},
};

inline void CROS_impl::accum_hemi(float* hemi_cube, Fvector3& dir, float scale)
{
    if (dir.x > 0)
        hemi_cube[CUBE_FACE_POS_X] += dir.x * scale;
    else
        hemi_cube[CUBE_FACE_NEG_X] -= dir.x * scale; //	dir.x <= 0

    if (dir.y > 0)
        hemi_cube[CUBE_FACE_POS_Y] += dir.y * scale;
    else
        hemi_cube[CUBE_FACE_NEG_Y] -= dir.y * scale; //	dir.y <= 0

    if (dir.z > 0)
        hemi_cube[CUBE_FACE_POS_Z] += dir.z * scale;
    else
        hemi_cube[CUBE_FACE_NEG_Z] -= dir.z * scale; //	dir.z <= 0
}

//////////////////////////////////////////////////////////////////////////
void CROS_impl::update(IRenderable* O)
{
    // clip & verify
    if (dwFrame == Device.dwFrame)
        return;
    dwFrame = Device.dwFrame;
    if (!O)
        return;
    if (!O->GetRenderData().visual)
        return;
    VERIFY(smart_cast<CROS_impl*>(O->renderable_ROS()));

    IGameObject* _object = smart_cast<IGameObject*>(O);
    const ObjectLight& tuned = *g_object_light;

    // select sample, randomize position inside object
    vis_data& vis = O->GetRenderData().visual->getVisData();
    Fvector position;
    O->GetRenderData().xform.transform_tiny(position, vis.sphere.P);
    position.y += tuned.above * vis.sphere.R;
    Fvector direction;
    direction.random_dir();

    // function call order is important at least for r1
    for (size_t i = 0; i < NUM_FACES; ++i)
    {
        hemi_cube[i] = 0;
    }

    bool bFirstTime = (0 == result_count);
    calc_sun_value(position, _object);
    calc_sky_hemi_value(position, _object);

    prepare_lights(position, O);

    // Process ambient lighting and approximate average lighting
    // Process our lights to find average luminescences
    const env::WeatherFrame& weather = env::frame().weather;
    Fvector accum = {weather.ambient.x, weather.ambient.y, weather.ambient.z};
    Fvector hemi = {weather.hemi_color.x, weather.hemi_color.y, weather.hemi_color.z};
    Fvector sun_ = env::frame().KeyLight().color;
    if (MODE & IRender_ObjectSpecific::TRACE_HEMI)
        hemi.mul(hemi_smooth);
    else
        hemi.mul(tuned.untraced);
    accum.add(hemi);
    if (MODE & IRender_ObjectSpecific::TRACE_SUN)
        sun_.mul(sun_smooth);
    else
        sun_.mul(tuned.untraced);
    accum.add(sun_);
    if (MODE & IRender_ObjectSpecific::TRACE_LIGHTS)
    {
        Fvector lacc = {0, 0, 0};
        float hemi_cube_light[NUM_FACES] = {0, 0, 0, 0, 0, 0};
        for (u32 lit = 0; lit < lights.size(); lit++)
        {
            light* L = lights[lit].source;
            float d = L->position.distance_to(position);

            float a = (1 / (L->attenuation0 + L->attenuation1 * d + L->attenuation2 * d * d) - d * L->falloff) *
                (L->flags.bStatic ? 1.f : tuned.moving_lamp);
            a = (a > 0) ? a : 0.0f;

            Fvector3 dir;
            dir.sub(L->position, position);
            dir.normalize_safe();

            // multiply intensity on attenuation and accumulate result in hemi cube face
            float koef =
                (lights[lit].color.r + lights[lit].color.g + lights[lit].color.b) / 3.0f * a * ps_r2_dhemi_light_scale;

            accum_hemi(hemi_cube_light, dir, koef);
            lacc.x += lights[lit].color.r * a;
            lacc.y += lights[lit].color.g * a;
            lacc.z += lights[lit].color.b * a;
        }
        const float minHemiValue = 1 / 255.f;

        float hemi_light = (lacc.x + lacc.y + lacc.z) / 3.0f * ps_r2_dhemi_light_scale;

        hemi_value += hemi_light;
        hemi_value = std::max(hemi_value, minHemiValue);

        for (size_t i = 0; i < NUM_FACES; ++i)
        {
            hemi_cube[i] += hemi_cube_light[i] * (1 - ps_r2_dhemi_light_flow) +
                ps_r2_dhemi_light_flow * hemi_cube_light[(i + NUM_FACES / 2) % NUM_FACES];
            hemi_cube[i] = std::max(hemi_cube[i], minHemiValue);
        }

        accum.add(lacc);
    }
    else
        accum = tuned.without_lamps;

    // clamp(hemi_value, 0.0f, 1.0f); //Possibly can change hemi value
    if (bFirstTime)
    {
        hemi_smooth = hemi_value;
        memcpy(hemi_cube_smooth, hemi_cube, NUM_FACES * sizeof(float));
    }

    update_smooth();
    approximate = accum;
}

static s32 roll_frames(const Ivector2& frames) { return ::Random.randI(frames.x, frames.y + 1); }

void CROS_impl::smart_update(IRenderable* O)
{
    if (!O)
        return;
    if (!O->GetRenderData().visual)
        return;

    --ticks_to_update;

    //	Acquire current position
    Fvector position;
    VERIFY(smart_cast<CROS_impl*>(O->renderable_ROS()));
    vis_data& vis = O->GetRenderData().visual->getVisData();
    O->GetRenderData().xform.transform_tiny(position, vis.sphere.P);

    if (ticks_to_update <= 0)
    {
        update(O);
        last_position = position;

        if (result_count < lt_hemisamples)
            ticks_to_update = roll_frames(g_object_light->refresh_new);
        else if (sky_rays_uptodate < lt_hemisamples)
            ticks_to_update = roll_frames(g_object_light->refresh_moving);
        else
            ticks_to_update = roll_frames(g_object_light->refresh_still);
    }
    else
    {
        if (!last_position.similar(position, g_object_light->moved))
        {
            sky_rays_uptodate = 0;
            update(O);
            last_position = position;

            if (result_count < lt_hemisamples)
                ticks_to_update = roll_frames(g_object_light->refresh_new);
            else
                ticks_to_update = roll_frames(g_object_light->refresh_moving);
        }
    }
}

extern float ps_r2_lt_smooth;

// hemi & sun: update and smooth
void CROS_impl::update_smooth(IRenderable* O)
{
    if (dwFrameSmooth == Device.dwFrame)
        return;

    dwFrameSmooth = Device.dwFrame;

    smart_update(O);

    float l_f = Device.fTimeDelta * ps_r2_lt_smooth;
    clamp(l_f, 0.f, 1.f);
    float l_i = 1.f - l_f;
    hemi_smooth = hemi_value * l_f + hemi_smooth * l_i;
    sun_smooth = sun_value * l_f + sun_smooth * l_i;
    for (size_t i = 0; i < NUM_FACES; ++i)
    {
        hemi_cube_smooth[i] = hemi_cube[i] * l_f + hemi_cube_smooth[i] * l_i;
    }

    update_wetness();
}

// The rays of hdir nearest to the vertical: the share of them that reaches the sky is the share of the rain that
// reaches the object.
constexpr int wet_rays[] = {7, 9, 12, 17, 20, 24};

void CROS_impl::update_wetness()
{
    if (result_count < lt_hemisamples)
        return;

    int open_rays = 0;
    for (const int ray : wet_rays)
        open_rays += result[ray];
    const float open = float(open_rays) / float(std::size(wet_rays));

    const ObjectWet& tuned = *g_object_wet;
    const SRainOnObjects rain = da_rain_on_objects(last_position);
    // An object that was not drawn for a while catches up on the time it missed.
    const float now = Device.fTimeGlobal;
    const float dt = _max(0.f, now - wet_time);
    if (rain.held || wet_time < 0.f)
        wet = rain.soaked * open;
    else if (rain.rate * open > tuned.least_rain && wet < open)
        wet = _min(open, wet + dt * open * (tuned.drizzle + tuned.downpour * rain.rate) / tuned.soak);
    else
        wet = _max(0.f, wet - dt / tuned.dry);
    wet_time = now;
}

void CROS_impl::calc_sun_value(Fvector& position, IGameObject* _object)
{
    light* sun = (light*)RImplementation.Lights.sun._get();

    if (MODE & IRender_ObjectSpecific::TRACE_SUN)
    {
        if (--result_sun < 0)
        {
            result_sun += ::Random.randI(lt_hemisamples / 4, lt_hemisamples / 2);
            Fvector direction;
            direction.set(sun->direction).invert().normalize();
            sun_value = !(g_pWorld->ObjectSpace.RayTest(
                            position, direction, g_object_light->sun_ray, collide::rqtBoth, &cache_sun, _object)) ?
                1.f :
                0.f;
        }
    }
}

void CROS_impl::calc_sky_hemi_value(Fvector& position, IGameObject* _object)
{
    // hemi-tracing
    if (MODE & IRender_ObjectSpecific::TRACE_HEMI)
    {
        sky_rays_uptodate += ps_r2_dhemi_count;
        sky_rays_uptodate = _min(sky_rays_uptodate, lt_hemisamples);

        for (u32 it = 0; it < (u32)ps_r2_dhemi_count; it++)
        { // five samples per one frame
            u32 sample = 0;
            if (result_count < lt_hemisamples)
            {
                sample = result_count;
                result_count++;
            }
            else
            {
                sample = (result_iterator % lt_hemisamples);
                result_iterator++;
            }

            // take sample
            Fvector direction;
            direction.set(hdir[sample][0], hdir[sample][1], hdir[sample][2]).normalize();
            result[sample] = !g_pWorld->ObjectSpace.RayTest(
                position, direction, g_object_light->sky_ray, collide::rqtStatic, &cache[sample], _object);
            //	Msg				("%d:-- %s",sample,result[sample]?"true":"false");
        }
    }
    int _pass = 0;
    for (int it = 0; it < result_count; it++)
        if (result[it])
            _pass++;
    hemi_value = float(_pass) / float(result_count ? result_count : 1);
    hemi_value *= ps_r2_dhemi_sky_scale;

    for (int it = 0; it < result_count; it++)
    {
        if (result[it])
        {
            accum_hemi(hemi_cube, Fvector3().set(hdir[it][0], hdir[it][1], hdir[it][2]), ps_r2_dhemi_sky_scale);
        }
    }
}

void CROS_impl::prepare_lights(Fvector& position, IRenderable* O)
{
    IGameObject* _object = smart_cast<IGameObject*>(O);
    float dt = Device.fTimeDelta;

    vis_data& vis = O->GetRenderData().visual->getVisData();
    float radius;
    radius = vis.sphere.R;
    // light-tracing
    BOOL bTraceLights = MODE & IRender_ObjectSpecific::TRACE_LIGHTS;
    if ((!O->renderable_ShadowGenerate()) && (!O->renderable_ShadowReceive()))
        bTraceLights = FALSE;
    if (bTraceLights)
    {
        // Select nearest lights
        Fvector bb_size = {radius, radius, radius};

        const ScratchScope scratch;
        ScratchVector<ISpatial*> lstSpatial(scratch);
        g_pGamePersistent->SpatialSpace.q_box(lstSpatial, STYPE_LIGHTSOURCEHEMI, position, bb_size);
        for (u32 o_it = 0; o_it < lstSpatial.size(); o_it++)
        {
            ISpatial* spatial = lstSpatial[o_it];
            light* source = (light*)(spatial->dcast_Light());
            VERIFY(source); // sanity check
            float R = radius + source->range;
            if (position.distance_to(source->position) < R
                && source->flags.bStatic
                )
                add(source);
        }

        // Trace visibility
        lights.clear();
        const ObjectLight& tuned = *g_object_light;
        for (s32 id = 0; id < s32(track.size()); id++)
        {
            // remove untouched lights
            xr_vector<CROS_impl::Item>::iterator I = track.begin() + id;
            if (I->frame_touched != Device.dwFrame)
            {
                track.erase(I);
                id--;
                continue;
            }

            // Trace visibility
            Fvector P, D;
            float amount = 0;
            light* xrL = I->source;
            Fvector& LP = xrL->position;
            P = position;

            // point/spot
            float f = D.sub(P, LP).magnitude();
            if (g_pWorld->ObjectSpace.RayTest(LP, D.div(f), f, collide::rqtStatic, &I->cache, _object))
                amount -= tuned.lamp_loss;
            else
                amount += tuned.lamp_gain;
            I->test += amount * dt;
            clamp(I->test, tuned.lamp_lowest, 1.f);
            I->energy = (1.f - tuned.lamp_follow) * I->energy + tuned.lamp_follow * I->test;

            //
            float E = I->energy * xrL->color.intensity();
            if (E > EPS)
            {
                // Select light
                lights.push_back(CROS_impl::Light());
                CROS_impl::Light& L = lights.back();
                L.source = xrL;
                L.color.mul_rgb(xrL->color, I->energy / tuned.lamp_over);
                L.energy = I->energy / tuned.lamp_over;
                if (!xrL->flags.bStatic)
                {
                    L.color.mul_rgb(tuned.moving_lamp_share);
                    L.energy *= tuned.moving_lamp_share;
                }
            }
        }

        // Sort lights by importance
        std::sort(lights.begin(), lights.end(), [](const Light& L1, const Light& L2)
        {
            return L1.energy > L2.energy;
        });
    }
}
} // namespace xray::render
