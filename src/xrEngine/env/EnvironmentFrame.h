// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the environment is this frame: one value the environment publishes as it ends its frame (CEnvironment::OnFrame) and
// nobody changes. Whoever draws, sounds, thinks or simulates reads this and never the services themselves; whoever makes
// wind, moves water or wets the glass tells the services (CEnvironment::wind, water, visor).
#pragma once

#include "GroundWater.h"
#include "Openness.h"
#include "RainField.h"
#include "Visor.h"
#include "Water.h"
#include "WeatherFrame.h"
#include "Wind.h"
#include "xrEngine/da_snow_field.h"

#include <atomic>

namespace env
{
struct EnvironmentFrame
{
    u32 device_frame{u32(-1)};
    float shader_time{}; // timers.x of the frame

    WeatherFrame weather;
    LightningFrame lightning;
    WindFrame wind;
    WaterFrame water;
    SPrecipState precipitation; // what falls at the eye, and the air
    RainFrame rain; // of any place
    GroundWetFrame wet; // the ground of any place
    OpennessFrame openness;
    Visor visor;

    // The one directional light of a frame, for whoever lights by a single one: the sun, or while a flash lasts the
    // discharge with the sun's light in its own. `dir` is the way the light goes.
    struct DirectLight
    {
        Fvector3 dir;
        Fvector3 color;
    };
    DirectLight KeyLight() const;
    // The fog's colour with the flash in it.
    Fvector3 FogColor() const { return Fvector3().add(weather.fog_color, lightning.fog); }
    // How much of the wind reaches a point: 0 under a roof, a part in the lee of a wall or a bank, 1 in the open.
    float WindExposure(const Fvector& pos) const { return openness.Wind(pos, wind.dir); }
    // Whether the rain and the snow fall on a point: a crown of leaves is no roof.
    bool UnderSky(const Fvector& pos) const { return openness.UnderSky(pos); }
    // The air as it moves at a point, m/s: the weather's wind as far as it reaches there, and what the local sources, the
    // walkers and the shots' wakes add to it.
    Fvector AirAt(const Fvector& pos, float height_above_ground = UsualHeight()) const;
    // The same without the walkers and the shots: what blows on a walker, whose own steps stir the air he stands in.
    Fvector WindAt(const Fvector& pos, float height_above_ground = UsualHeight()) const;
    // The local sources' part of it: each moves the air on its own side of a roof.
    Fvector StirAt(const Fvector& pos) const;
    // How much of a puddle there is at a point, 0..1: the mask of r3\da_puddles.h. ground_ny is the y of the ground's normal.
    float PuddleAt(const Fvector& pos, float ground_ny) const
    {
        return UnderSky(pos) ? water.PuddleAt(pos, ground_ny, wet.At(pos).pool) : 0.f;
    }
};

// The frame published last. Any thread.
const EnvironmentFrame& frame();
// What frame() was a device frame ago, for whoever draws a motion: the same as frame() while the environment stands (a
// pause).
const EnvironmentFrame& previous_frame();

// For the environment alone: the next frame, whose every member is to be written anew, and its publication. Several
// publications in one device frame leave the previous frame as it is.
EnvironmentFrame& next_frame();
void publish();
// The environment comes or goes: every frame is an empty one, with nothing of its services in it.
void forget_frames();

// What the drawing tells the environment. Written by the renderer at any time, read by the services as they need it.
struct Feedback
{
    // How much green there is round the camera, 0..1.
    std::atomic<float> green{};
    // Whether there is grass under a walker, by WindFrame::presses: 1 or 0.
    std::atomic<float> press_grass[WindFrame::max_motors]{};
    // The share of the ground the puddles take as they are drawn, 0..1; 0 where they are not.
    std::atomic<float> puddle_size{};
};
Feedback& feedback();
} // namespace env
