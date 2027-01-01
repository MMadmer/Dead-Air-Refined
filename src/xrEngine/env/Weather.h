// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The weather: the cycles and the effects of the configs, the clock they run by, the two keys the moment lies between and
// the mix of them. CEnvironment owns the one there is and publishes it as EnvironmentFrame::weather, which is what
// everybody but the environment's own services reads.
#pragma once

#include "Timeline.h"
#include "WeatherFrame.h"
#include "WeatherKeys.h"

#include "xrCommon/xr_map.h"

#include <utility>

class CEffect_Thunderbolt;
class CLensFlare;

// The seconds of a day.
#define DAY_LENGTH 86400.f

extern float g_env_time_pin; // env_time_pin: the second of the day the weather holds, or a negative number
extern float psVisDistance; // rs_vis_distance: how much farther than its weather says the eye sees

// The weather of a moment: a mix of two keys with the level's modifiers in it.
class CEnvDescriptorMixer : public CEnvDescriptor
{
public:
    float weight{};
    float modif_power{1.f};
    float fog_near{};
    float fog_far{};
    Fvector4 env_color{};
    env::SkySun sky_sun;

    bool soc_style{};

    float own_rain{}; // rain_density without the rain of the timeline that plays
    env::FrontFrame front; // of the timeline that plays

    // How far through the pair the ambient of its second key takes over: drawn once, so a mix of two ambients is one
    // of them at a time and not a coin tossed every frame.
    float ambient_turn{};

    CEnvDescriptorMixer();

    // Two keys become the current pair.
    void begin_pair(const CEnvDescriptor& A, const CEnvDescriptor& B);

    void lerp(const env::Weather& weather, const CEnvDescriptor& A, const CEnvDescriptor& B, float f, const CEnvModifier& M, float m_power);
    // What follows from the fog and the colours: where the fog begins and ends, the colour of the reflections.
    void derive();

    void ed_show_params(const env::Weather& weather); // ImGui editor
};

namespace env
{
class Weather
{
public:
    // The keys of a weather by their time.
    struct Keys : xr_vector<CEnvDescriptor*>
    {
        bool soc_style{}; // a Shadow of Chernobyl config: the reflections take the sky's colour, not the hemisphere's
        Timeline timeline; // of an effect
    };
    struct ByText
    {
        bool operator()(const shared_str& x, const shared_str& y) const { return xr_strcmp(x, y) < 0; }
    };
    using Set = xr_map<shared_str, Keys, ByText>;

    Weather();
    ~Weather();
    Weather(const Weather&) = delete;
    Weather& operator=(const Weather&) = delete;

    // Every weather of the configs, with the suns and the thunder their keys name asked of the two effects; the first cycle
    // begins. What is loaded already stays.
    void Load(CLensFlare& flares, CEffect_Thunderbolt& bolts);
    void Unload();
    // The level's own: its modifiers and its ambients.
    void LoadLevel(const shared_str& level);
    // Written back into the configs; `soc_config` takes the keys of the Shadow of Chernobyl style.
    void Save(CInifile& soc_config) const;

    // ---- The clock, seconds of the day
    // The level's time and how fast it goes. The clock the keys are laid on is the level's, moved so that the cycles' dawn
    // and dusk fall on the season's (da_sky_clock, docs/dead-air/WEATHER.md); an effect holds the move while it plays.
    void SetClock(float level_time, float factor);
    // So many seconds of the sky are left out before the level's clock follows. An effect with keys is carried along and
    // goes on from where it stood; one without them loses the seconds as the level's clock comes after.
    void Skip(float seconds);
    float Clock() const { return m_clock; }
    float LevelClock() const { return m_level_clock; }
    float Factor() const { return m_factor; }
    static float Normalize(float time);

    // ---- What plays
    // Another cycle: at once, or as the pair of now ends. An effect that plays goes on over it unless it is forced.
    void SetCycle(const shared_str& name, bool forced = false);
    // A cycle laid over the weather's own for a picture (the photo mode, the map of a level), at once; an empty name takes it
    // away. The weather's own goes on being set beneath it and is the one that comes back.
    void LayCycle(const shared_str& name);
    // The cycle the climate set last, empty when the sky is not its own (the weather manager of the scripts says so). Another
    // one set since holds till the sky of the climate changes: the climate does not drive it meanwhile.
    void SetClimateCycle(const shared_str& name) { m_climate_cycle = name; }
    const shared_str& ClimateCycle() const { return m_climate_cycle; }
    bool ClimateDrives() const { return m_climate_cycle.size() && m_climate_cycle == m_cycle_name; }
    // An effect over the cycle: the weather of now goes over into it and back out of it by itself. One without keys, only
    // a timeline, leaves the sky to the cycle and the climate. False, with the reason in the log, when one plays already
    // or no weather is there yet.
    bool PlayEffect(const shared_str& name);
    // The same with so many seconds of it left: a loaded game's.
    bool PlayEffectFrom(const shared_str& name, float time_left);
    void StopEffect();
    bool EffectPlays() const { return m_effect; }
    // The same, one with a sky of its own: the climate waits for its end.
    bool EffectRules() const { return m_effect && m_effect_end; }
    float EffectTimeLeft() const { return m_effect_time; }
    // The timeline of the effect that plays, null without one, and where it is at a place while it plays: seconds of the
    // game's clock, as the times of the effect's keys.
    const Timeline* Storm() const { return m_effect && *m_timeline ? m_timeline : nullptr; }
    float StormTime(const Fvector& at) const { return m_effect_length - m_effect_time - m_timeline->Delay(at) * m_factor; }
    const shared_str& Name() const { return m_name; } // of the cycle or the effect
    const shared_str& CycleName() const { return m_laid_name.size() ? m_laid_name : m_cycle_name; } // seen, or under the effect
    // No key is current: the next mix chooses anew.
    void Reset();
    // Whether the weather was cut since the last call and not led over into: a forced cycle, a reset.
    bool TakeCut() { return std::exchange(m_cut, false); }

    // ---- The moment
    // The weather of now for an eye there.
    void Mix(const Fvector& eye);
    // The key that comes after the pair, null without one, and the seconds till then as the clock goes now.
    const CEnvDescriptor* Next() const;
    float PairLeft() const;

    CEnvDescriptorMixer now;
    CEnvDescriptor* pair[2]{};

    // ---- What a key names, by the name in the config
    CEnvAmbient* Ambient(const shared_str& section, const CInifile* config = nullptr);
    CLensFlareDescriptor* Sun(const shared_str& section);
    SThunderboltCollection* Bolts(const shared_str& section);

    Set cycles;
    Set effects;
    xr_vector<CEnvAmbient*> ambients;
    xr_vector<CEnvModifier> modifiers;

    // For the editor's window.
    Keys* Playing() { return m_keys; }
    CLensFlare* Flares() const { return m_flares; }
    CEffect_Thunderbolt* Thunder() const { return m_bolts; }
    void Use(CEnvDescriptor* first, CEnvDescriptor* second);
    // The two keys `time` lies between, and the first one at it or after it.
    static std::pair<CEnvDescriptor*, CEnvDescriptor*> Around(const Keys& keys, float time);
    static CEnvDescriptor* At(const Keys& keys, float time);

private:
    CEnvDescriptor* Key(const shared_str& time, const CInifile* config, pcstr section = nullptr);
    void LoadCycles();
    void LoadEffects();
    void LoadLevelAmbients(const shared_str& level);
    void SaveSet(const Set& set, CInifile& soc_config, pcstr place, pcstr folder, pcstr soc_list) const;
    Set::iterator FindCycle(const shared_str& name);
    void ShowCycle(Set::iterator cycle, bool forced);
    void Play(const shared_str& name, Keys& keys);
    // The keys of the effect lie on the sky's clock as its seconds left say: both move together.
    void MoveEffect(float from, float to);
    void Step();
    // The mix with what the timeline adds to it.
    void Blow(const Timeline& storm, const Fvector& eye);

    CInifile* m_ambients_config{};
    CInifile* m_sounds_config{};
    CInifile* m_effects_config{};
    CLensFlare* m_flares{};
    CEffect_Thunderbolt* m_bolts{};

    float m_clock{};
    float m_level_clock{};
    float m_factor;
    // m_clock - m_level_clock, eased after an effect held it or the season jumped; the level's clock it was last worked
    // out at, negative before the first time.
    float m_offset{};
    float m_offset_at{-1.f};
    bool m_jumped{}; // the clock jumped (a sleep): the keys around the old moment no longer hold

    Keys* m_keys{}; // what plays: a cycle's or an effect's
    shared_str m_name;
    shared_str m_cycle_name;
    shared_str m_laid_name;
    shared_str m_climate_cycle;
    bool m_effect{};
    float m_effect_time{};
    float m_effect_length{}; // from the first of its times to its end
    const Timeline* m_timeline{}; // of the effect, empty or not
    CEnvDescriptor* m_effect_end{}; // the effect's last key, null when it has none
    CEnvDescriptor* m_after[2]{}; // the keys of the cycle an effect hands over to
    bool m_cut{};
};
} // namespace env
