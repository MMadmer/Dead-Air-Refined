#pragma once

#include "Include/xrRender/EnvironmentRender.h"

namespace xray::render
{
class dxEnvironmentRender : public IEnvironmentRender
{
public:
    dxEnvironmentRender();
    ~dxEnvironmentRender() override;

    bool Show(const env::SkyPictures& first, const env::SkyPictures& second, const env::SkyPictures* next) override;
    void Clear() override;
    void RenderSky(const env::WeatherFrame& weather, CLensFlare& sun) override;
    void RenderClouds(const env::WeatherFrame& weather) override;

private:
    // A sky's textures: held, whether they are loaded or not.
    struct Pictures
    {
        env::SkyPictures names;
        ref_texture sky;
        ref_texture sky_env;
        ref_texture clouds;

        // The textures of these names, not loaded.
        void Take(const env::SkyPictures& wanted);
        // `now`, or asked of the loaders; true once all of them are there.
        bool Load(bool now);
    };
    // The two that are drawn, the two the weather is between and the one it comes to next.
    Pictures shown[2];
    Pictures wanted[2];
    Pictures ahead;

    // What the dome, the clouds and the sky of the moment (da_sky.h) read; `anew`: other pictures than before.
    void Bind(bool anew);

    STextureList sky_r_textures;
    STextureList clouds_r_textures;

    ref_shader sh_2sky;
    ref_geom sh_2geom;

    ref_shader clouds_sh;
    ref_geom clouds_geom;

    u32 tsky0_tstage{};
    u32 tsky1_tstage{};
    u32 tclouds0_tstage{};
    u32 tclouds1_tstage{};

    // What the dome and the clouds read beside their pictures, at every stage that reads it: the exposure and the tables of
    // r3\da_sky_relight.h.
    STextureList sky_tables;
    STextureList clouds_tables;

    ref_texture tonemap;
};
} // namespace xray::render
