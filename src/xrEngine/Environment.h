#pragma once

#include "EngineAPI.h"
#include "IGame_Persistent.h"
#include "editor_base.h"
#include "env/EffectsWorld.h"
#include "env/EnvironmentFrame.h"
#include "env/GroundWater.h"
#include "env/RainField.h"
#include "env/Sky.h"
#include "env/Weather.h"
#include "env/WeatherLayers.h"

#include "xrCommon/xr_vector.h"

class CEffect_Rain;
class CEffect_WindVeg;
class CEffect_Thunderbolt;
class CLensFlare;

// The owner of the environment's services: steps them in their order once a frame and publishes what they came to
// (env::frame(), what everybody else reads). A service is told of things directly - a shot wakes the wind, a boot the
// water, a script changes the weather.
class CEnvironment final : public IEnvironment,
                           public xray::editor::ide_tool
{
public:
    env::Weather weather;
    env::WeatherLayers layers;
    env::Sky sky;
    env::Wind wind;
    env::Water water;
    env::Openness openness;
    env::RainField rain_field;
    env::GroundWater ground;
    env::Visor visor;
    env::EffectsWorld effects_world;
    float season{}; // the factor the scripts set, for the shaders

    // Every tree of the level by its root, said by the renderer as a level is loaded and until it is unloaded: the plants'
    // sound and the bake of the snow go by it.
    xr_vector<Fvector> level_trees;
    // The boxes of every water surface the renderer draws in the level, said the same way (env/DrawnWater.h).
    xr_vector<Fbox> level_water;

    CEffect_Rain* eff_Rain{};
    CEffect_WindVeg* eff_WindVeg{};
    CLensFlare* eff_LensFlare{};
    CEffect_Thunderbolt* eff_Thunderbolt{};

    CEnvironment();
    ~CEnvironment() override;

    void load() override;
    void unload() override;
    void LoadLevel(const shared_str& level) override;
    void save() const;

    void OnFrame() override;
    // The weather of now under the camera with what the modules lay over it, and its sky.
    void Mix();
    // What the weather says to the wind now.
    env::WindDrive wind_drive() const;
    // The weather of now for this frame's state, without the flash. precip: what falls at the eye.
    env::WeatherFrame weather_frame(const SPrecipState& precip) const;
    // This frame's state for everybody else (env::frame()).
    void Publish();
    void ForgetWorld() override;
    void LayCycle(const shared_str& cycle) override { weather.LayCycle(cycle); }
    // The next frame is of another moment: what falls and lies is there at once.
    void Jump() { m_game_ms = 0; }
    const effects::World& EffectsWorld() const override { return effects_world; }
    Fvector BreezeAt(const Fvector& point) const override { return env::frame().wind.BreezeAt(point); }
    OpenWind TellOpenWind() const override;
    Fvector SunlightWay() const override;

    void RenderSky();
    void RenderFlares();
    void RenderLast();

    float GetRainVolume() const; // how open the place of the view entity is, whatever falls. See Rain.h.
    // The rain arriving at the head: density x sky cover.
    float GetRainExposure() const;
    float GetRainCover() const; // the sky cover at the eye the exposure carries, 1 in the open
    void QaRainReport() const;

    void SetSeason(float factor);

    // The weather editor's window.
    void on_tool_frame() override;

private:
    pcstr tool_name() const override { return "Weather Editor"; }

    u64 m_game_ms{}; // the game's clock of the last frame with a level
};

namespace env
{
// The services themselves, for whoever tells them of something. There are some while there is a g_pGamePersistent.
[[nodiscard]] inline CEnvironment& services() { return static_cast<CEnvironment&>(*g_pGamePersistent->pEnvironment); }
} // namespace env
