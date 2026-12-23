#include "stdafx.h"
#include "Common/LevelStructure.hpp"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "R_light.h"
#include "Light_DB.h"

namespace xray::render
{
CLight_DB::CLight_DB() : sun(nullptr) {}
CLight_DB::~CLight_DB() {}
void CLight_DB::Load(IReader* fs)
{
    IReader* F = fs->open_chunk(fsL_LIGHT_DYNAMIC);
    {
        // Light itself
        sun = nullptr;

		const size_t size = F->length();
        const size_t element = sizeof(Flight) + 4;
        const size_t count = (size / element);
        VERIFY((count * element) == size);
        v_static.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            light* L = Create();
            L->flags.bStatic = true;

            Flight Ldata;
            F->advance(sizeof(u32)); // u32 controller = F->r_u32();
            F->r(&Ldata, sizeof(Flight));

            Ldata.specular.set(Ldata.diffuse);
            Ldata.specular.mul_rgb(0.2f);

            if (Ldata.type == Flight::Type::Directional)
            {
                Fvector tmp_R;
                tmp_R.set(1, 0, 0);

                L->set_type(IRender_Light::DIRECT);
                L->set_shadow(true);
                L->set_rotation(Ldata.direction, tmp_R);

                sun = L;
            }
            else
            {
                Fvector tmp_D, tmp_R;
                tmp_D.set(0, 0, -1); // forward
                tmp_R.set(1, 0, 0); // right

                // point
                L->set_type(IRender_Light::POINT);
                L->set_position(Ldata.position);
                L->set_rotation(tmp_D, tmp_R);
                L->set_range(Ldata.range);
                L->set_color(Ldata.diffuse);
                L->set_shadow(true);
                L->set_active(true);

                v_static.push_back(L);
            }
        }
    }
    F->close();

    R_ASSERT2(sun, "Where is sun?");
}

void CLight_DB::LoadHemi()
{
    string_path fn_game;
    if (FS.exist(fn_game, "$level$", "build.lights"))
    {
        IReader* F = FS.r_open(fn_game);
        {
            // Hemispheric light chunk
            IReader* chunk = F->open_chunk(fsL_HEADER);

            if (chunk)
            {
                const size_t size = chunk->length();
                const size_t element = sizeof(R_Light);
                const size_t count = size / element;
                VERIFY(count * element == size);
                v_hemi.reserve(count);
                for (size_t i = 0; i < count; i++)
                {
                    R_Light Ldata;
                    chunk->r(&Ldata, sizeof(R_Light));

                    if (Ldata.type == gvk::LIGHT_POINT)
                    {
                        Fvector tmp_D, tmp_R;
                        tmp_D.set(0, 0, -1); // forward
                        tmp_R.set(1, 0, 0); // right

                        light* L = Create();
                        L->flags.bStatic = true;
                        L->set_type(IRender_Light::POINT);
                        L->set_position(Ldata.position);
                        L->set_rotation(tmp_D, tmp_R);
                        L->set_range(Ldata.range);
                        L->set_color(Ldata.diffuse.x, Ldata.diffuse.y, Ldata.diffuse.z);
                        L->set_active(true);
                        L->spatial.type = STYPE_LIGHTSOURCEHEMI;
                        L->set_attenuation_params(
                            Ldata.attenuation0, Ldata.attenuation1, Ldata.attenuation2, Ldata.falloff);

                        v_hemi.push_back(L);
                    }
                }
                chunk->close();
            }
        }
        FS.r_close(F);
    }
}

void CLight_DB::Unload()
{
    v_static.clear();
    v_hemi.clear();
    sun.destroy();
}

light* CLight_DB::Create()
{
    light* L = xr_new<light>();
    L->flags.bStatic = false;
    L->flags.bActive = false;
    L->flags.bShadow = true;
    return L;
}

void CLight_DB::add_light(light* L)
{
    // A zero-range source lights nothing but still walks the whole pipeline, and its
    // projection (far = range + epsilon below the near plane) is degenerate. The actor
    // torch keeps such a light around while switched off.
    if (L->range <= EPS_L)
        return;

    if (Device.dwFrame == L->frame_render)
        return;
    L->frame_render = Device.dwFrame;
    if (L->flags.bStatic && !ps_r2_ls_flags.test(R2FLAG_R1LIGHTS))
        return;
    L->Export(package);
}

void CLight_DB::Update()
{
    // set sun params
    if (sun)
    {
        light* _sun = (light*)sun._get();
        const env::WeatherFrame& weather = env::frame().weather;
        VERIFY(_valid(weather.sun_dir));
#ifdef DEBUG
        if (weather.sun_dir.y >= 0)
        {
            Log("weather.sun_dir", weather.sun_dir);
            Log("weather.wind_velocity", weather.wind_velocity);
            Log("weather.sun_color", weather.sun_color);
            Log("weather.rain_color", weather.rain_color);
            Log("weather.rain_density", weather.rain_density);
            Log("weather.fog_distance", weather.fog_distance);
            Log("weather.fog_density", weather.fog_density);
            Log("weather.fog_color", weather.fog_color);
            Log("weather.far_plane", weather.far_plane);
            Log("weather.sky_rotation", weather.sky_rotation);
            Log("weather.sky_color", weather.sky_color);
        }
#endif

        VERIFY2(weather.sun_dir.y < 0, "Invalid sun direction settings in evironment-config");
        Fvector dir, pos;

        if (ps_r2_sun_complex && !RImplementation.is_sun_static())
        {
            // true sunlight direction
            dir.set(weather.sun_dir).normalize();
        }
        else
        {
            // for some reason weather.sun_dir can point-up
            dir.set(0.0f, -0.75f, 0.0f).add(weather.sun_dir);
            u32 counter = 0;
            while (dir.magnitude() < 0.001f && counter < 10)
            {
                dir.add(weather.sun_dir);
                ++counter;
            }
            dir.normalize();
        }
        pos.mad(Device.vCameraPosition, dir, -500.f);

        sun->set_rotation(dir, _sun->right);
        sun->set_position(pos);
        sun->set_color(weather.sun_color.x * ps_r2_sun_lumscale, weather.sun_color.y * ps_r2_sun_lumscale, weather.sun_color.z * ps_r2_sun_lumscale);
        sun->set_range(600.f);
    }
    // Clear selection
    package.clear();
}
} // namespace xray::render
