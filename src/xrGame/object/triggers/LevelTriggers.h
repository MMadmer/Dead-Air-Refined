// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The volumes of the level that is up which listen for its objects (TriggerWorld.h): anomalies, zones of scripts, ways to
// other levels. An object that is one answers CGameObject::cast_trigger_volume.
#pragma once

#include "xrCore/_sphere.h"

class CGameObject;

namespace LevelTriggers
{
// The volume of the object looks who is inside: in every turn of the object while it wants to hear of them.
void look(CGameObject& owner);
// The object has left the place the level found it at, or came to the level, or can be met where it stands from now on.
void moved(CGameObject& object, const Fsphere& from);
// Once a frame, after the turns of the objects: who came and who left is told.
void update();
} // namespace LevelTriggers
