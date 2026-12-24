// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrSound/Sound.h"

class IGameObject;
class ISpatial;

// What moves round the listener and stands in the way of sounds: doors, cars, large things. The sound engine is told of
// all of it a few times a second.
class CSoundObstacles
{
    u32 m_told_at{};
    xr_vector<ISpatial*> m_near;
    xr_vector<SoundObstacle> m_told;

    void add(IGameObject& object);
    void add_box(const IGameObject& object, u16 bone, const Fmatrix& place, const Fobb& box, u16 material);

public:
    void Update();
};
