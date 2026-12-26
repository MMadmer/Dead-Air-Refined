// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/XMS/xms_level_things.h"
#include "level/level_sounds.h"

#include <span>

class CParticlesObject;

// What the modules' overlay.things dress a level with for the eye: effects, lights and models
// with their motions. Nothing of it is an object of the game: nothing saves it, nothing collides
// with it, nothing but the renderer and the clock touch it. A game level and a level drawn under
// the main menu are dressed the same way.
class XmsLevelDress
{
public:
    XmsLevelDress();
    XmsLevelDress(const XmsLevelDress&) = delete;
    XmsLevelDress& operator=(const XmsLevelDress&) = delete;
    ~XmsLevelDress();

    // `sounds`: the sounds too. A game's level plays them with its own (CLevelSoundManager); a level under the
    // menu has nobody else to.
    void Load(const XMS::LevelThings& things, bool sounds = false);
    // Main thread, once a frame before the scene is drawn: the motions and the places of the
    // models that hang on another model's bone.
    void Update();
    // The sounds by the level's time of day, milliseconds after midnight.
    void UpdateSounds(u32 day_ms);
    void Clear();

    size_t Models() const { return m_models.size(); }
    // Every fire of every dress up now: where its light stands at rest and the width of its bed, metres. The snow
    // thaws round them as round a lit campfire.
    template <typename F>
    static void ForEachFire(F&& f)
    {
        for (const XmsLevelDress* d : s_live)
            for (const Fire& fire : d->m_fires)
                f(fire.position, fire.size);
    }
    // Every patch of trodden snow of every dress up now, with a seed of its own: the same ragged edge every frame.
    template <typename F>
    static void ForEachTrodden(F&& f)
    {
        for (const XmsLevelDress* d : s_live)
            for (const Trodden& t : d->m_trodden)
                f(t.patch, t.seed);
    }
    // xms_level_dress: what stands where
    void Describe() const;
    // A disconnect deletes every effect the game plays: the dress gives its own back before it, and Update plays
    // them again.
    void LetEffectsGo();

private:
    class Model;
    void PlayEffects();
    void LoadFogs(const XMS::LevelThings& things);
    void AddFog(const xr_string& profile, const Fmatrix& box, std::span<const Fmatrix> solids);
    xr_vector<CParticlesObject*> m_particles;
    // what the effects are and where they stand, to play them again; the fogs only while the settings let them
    struct Effect
    {
        shared_str name;
        Fmatrix at;
        bool fog = false;
    };
    xr_vector<Effect> m_effects;
    bool m_effects_gone{};
    bool m_fogs_play{};
    xr_vector<ref_light> m_lights;
    // The lights that flicker as a fire: which, and how they stand at rest.
    struct Fire
    {
        ref_light light;
        Fcolor color;
        Fvector position;
        float range;
        float size;
        u32 seed;
    };
    xr_vector<Fire> m_fires;
    struct Trodden
    {
        XMS::LevelTrodden patch;
        u32 seed;
    };
    xr_vector<Trodden> m_trodden;
    xr_vector<Model*> m_models;
    xr_vector<SStaticSound> m_sounds;
    static xr_vector<XmsLevelDress*> s_live;
};
