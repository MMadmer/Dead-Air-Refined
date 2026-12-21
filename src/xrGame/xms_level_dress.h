// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrCore/XMS/xms_level_things.h"
#include "level_sounds.h"

class CParticlesObject;

// What the modules' overlay.things dress a level with for the eye: effects, lights and models
// with their motions. Nothing of it is an object of the game: nothing saves it, nothing collides
// with it, nothing but the renderer and the clock touch it. A game level and a level drawn under
// the main menu are dressed the same way.
class XmsLevelDress
{
public:
    XmsLevelDress() = default;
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
    // xms_level_dress: what stands where
    void Describe() const;

private:
    class Model;
    xr_vector<CParticlesObject*> m_particles;
    xr_vector<ref_light> m_lights;
    xr_vector<Model*> m_models;
    xr_vector<SStaticSound> m_sounds;
};
