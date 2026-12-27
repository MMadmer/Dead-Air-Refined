// LightTrack.h: interface for the CLightTrack class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

namespace xray::render
{
const float lt_inc = 4.f;
const float lt_dec = 2.f;
const int lt_hemisamples = 26;

// The rain as the objects under it take it (da_wet_model.h).
struct SRainOnObjects
{
    float rate; // falling now, 0..1
    float soaked; // what stood in it all along holds
    bool held; // soaked is given, not grown (r__puddles_force, the effect switched off)
};
SRainOnObjects da_rain_on_objects(const Fvector& place);

class CROS_impl : public IRender_ObjectSpecific
{
public:
    enum CubeFaces
    {
        CUBE_FACE_POS_X,
        CUBE_FACE_POS_Y,
        CUBE_FACE_POS_Z,
        CUBE_FACE_NEG_X,
        CUBE_FACE_NEG_Y,
        CUBE_FACE_NEG_Z,
        NUM_FACES
    };

    struct Item
    {
        u32 frame_touched; // to track creation & removal
        light* source; //
        collide::ray_cache cache; //
        float test; // note range: (-1[no]..1[yes])
        float energy; //
    };
    struct Light
    {
        light* source;
        float energy;
        Fcolor color;
    };

public:
    // general
    u32 MODE;
    u32 dwFrame;
    u32 dwFrameSmooth;

    //
    xr_vector<Item> track; // everything what touches
    xr_vector<Light> lights; //

    bool result[lt_hemisamples];
    collide::ray_cache cache[lt_hemisamples];
    collide::ray_cache cache_sun;
    s32 result_count;
    u32 result_iterator;
    u32 result_frame;
    s32 result_sun;

public:
    u32 shadow_gen_frame;
    u32 shadow_recv_frame;
    int shadow_recv_slot;

private:
    float hemi_cube[NUM_FACES];
    float hemi_cube_smooth[NUM_FACES];

    float hemi_value;
    float hemi_smooth;
    float sun_value;
    float sun_smooth;

    Fvector approximate;

    Fvector last_position;
    s32 ticks_to_update;
    s32 sky_rays_uptodate;

    float wet; // the rain on the object, 0..1
    float wet_time; // when it was last brought up to date, below 0 never
public:
    virtual void force_mode(u32 mode) { MODE = mode; };
    virtual float get_luminocity()
    {
        float result_ = _max(approximate.x, _max(approximate.y, approximate.z));
        clamp(result_, 0.f, 1.f);
        return (result_);
    };
    virtual float get_luminocity_hemi() { return get_hemi(); }
    virtual float* get_luminocity_hemi_cube() { return hemi_cube_smooth; }
    void add(light* L);
    void update(IRenderable* O);
    void update_smooth(IRenderable* O = nullptr);

    ICF float get_hemi()
    {
        if (dwFrameSmooth != Device.dwFrame)
            update_smooth();
        return hemi_smooth;
    }
    // The last smoothed value without the frame's update: asking get_hemi first would use up the update without the
    // object it needs (update_smooth stamps the frame), and the model would keep its old light.
    ICF float peek_hemi() const { return hemi_smooth; }
    ICF float get_sun()
    {
        if (dwFrameSmooth != Device.dwFrame)
            update_smooth();
        return sun_smooth;
    }
    ICF Fvector3& get_approximate()
    {
        if (dwFrameSmooth != Device.dwFrame)
            update_smooth();
        return approximate;
    }

    ICF float get_wet()
    {
        if (dwFrameSmooth != Device.dwFrame)
            update_smooth();
        return wet;
    }

    const float* get_hemi_cube()
    {
        if (dwFrameSmooth != Device.dwFrame)
            update_smooth();
        return hemi_cube_smooth;
    }

    CROS_impl();
    virtual ~CROS_impl(){};

private:

    // Accumulates light from direction for corresponding faces
    static inline void accum_hemi(float* hemi_cube, Fvector3& dir, float scale);

    // Calculates sun part of ambient occlusion
    void calc_sun_value(Fvector& position, IGameObject* _object);

    // Calculates sky part of ambient occlusion
    void calc_sky_hemi_value(Fvector& position, IGameObject* _object);

    // Soaks the object where the sky is open over it and dries it
    void update_wetness();

    // prepares static or hemisphere lights for ambient occlusion calculations
    void prepare_lights(Fvector& position, IRenderable* O);

    //	Updates only if makes a desizion that update is necessary
    void smart_update(IRenderable* O);
};
} // namespace xray::render
