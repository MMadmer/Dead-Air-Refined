// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrEngine/Feel_Touch.h"

class CActor;
class CWeapon;

// What the player's hands feel of the game through a gamepad: the motors, the triggers of a DualSense and its light.
namespace GamepadFeel
{
void Shot(const CWeapon& weapon);
void KnifeBlow(float strength); // 0..1
void Explosion(const Fvector& position, float radius);
void Landing(float speed); // metres a second

// Once a frame for the player in charge: the triggers follow the weapon in hand, the light his state.
void Update(CActor& actor);
// No player in charge: the triggers are loose and the light is the game's own.
void Rest();

// A script's word on the light, for so many seconds.
void HoldLight(u32 color, float seconds);
} // namespace GamepadFeel
