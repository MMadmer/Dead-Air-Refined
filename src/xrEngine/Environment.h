#pragma once

#include "editor_base.h"
#include "env/EnvironmentFrame.h"
#include "env/Sky.h"
#include "env/Weather.h"

#include "xrCommon/xr_vector.h"

class CEffect_Rain;
class CEffect_WindVeg;
class CEffect_Thunderbolt;
class CLensFlare;

// The owner of the environment's services: steps them in their order once a frame and publishes what they came to
// (env::frame(), what everybody else reads). A service is told of things directly - a shot wakes the wind, a boot the
// water, a script changes the weather.
class CEnvironment : public xray::editor::ide_tool
{
public:
    env::Weather weather;
    env::Sky sky;
    env::Wind wind;
    env::Water water;
    env::Openness openness;
    env::Visor visor;
    float season{}; // the factor the scripts set, for the shaders

    // Every tree of the level by its root, said by the renderer as a level is loaded and until it is unloaded: the plants'
    // sound and the bake of the snow go by it.
    xr_vector<Fvector> level_trees;

    CEffect_Rain* eff_Rain{};
    CEffect_WindVeg* eff_WindVeg{};
    CLensFlare* eff_LensFlare{};
    CEffect_Thunderbolt* eff_Thunderbolt{};

    CEnvironment();
    ~CEnvironment() override;

    void load();
    void unload();
    // What a level has of its own: its weather and the materials of its water.
    void LoadLevel(const shared_str& level);
    void save() const;

    void OnFrame();
    // The weather of now under the camera, and its sky.
    void Mix();
    // What the weather says to the wind now.
    env::WindDrive wind_drive() const;
    // The weather of now for this frame's state, without the flash.
    env::WeatherFrame weather_frame() const;
    // This frame's state for everybody else (env::frame()).
    void Publish();
    // The world is gone, a level's or the menu's: so are its water, its snow and its openness, for everybody.
    void ForgetWorld();

    void RenderSky();
    void RenderClouds();
    void RenderFlares();
    void RenderLast();

    float GetRainVolume();
    // The rain arriving at the head: density x sky cover, no daylight term. See Rain.h.
    float GetRainExposure() const;
    float GetRainCover() const; // the sky cover at the eye the exposure carries, 1 in the open
    void QaRainReport() const;

    void SetSeason(float factor);

    // The weather editor's window.
    void on_tool_frame() override;

private:
    pcstr tool_name() const override { return "Weather Editor"; }
};
