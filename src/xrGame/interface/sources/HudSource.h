// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What happens to the player at once and is told to the HUD by whoever saw it (object/Screen.h).
#pragma once

class CGrenade;
struct GAME_NEWS_DATA;

namespace sources
{
void tell_news(const GAME_NEWS_DATA& news);
// Somebody new is near.
void sound_contact();
void mark_grenade(CGrenade& grenade);
// The marked grenades that are still dangerous, seen from `around`.
void turn_grenade_marks(const Fvector& around);
} // namespace sources

// The last dose a dosimeter measured, the actor's radiation (0..1) then, and when; below zero when none was. The player is
// told his dose only when he measures it: the window of things shows this, never the live value
// (dead_air_x64_dosimeter.script keeps it in the save).
namespace measured_dose
{
void set(float radiation, pcstr when);
float value();
pcstr when();
} // namespace measured_dose
