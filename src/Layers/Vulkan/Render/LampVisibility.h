// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which lamps light something the main view shows (docs/dead-air/LIGHT_VOLUMES.md, "Lamps out of sight"). A frame asks its
// depth of every lamp that lies on the screen whole, in one dispatch over the depth pyramid (r3\da_lamp_seen.cs); the
// answers come back in a small buffer when the card is done, and a lamp that no answer shows leaves the frame with its
// shadow maps. Main thread, immediate context.
#pragma once

#include "LampSight.h"

namespace xray::render
{
class light;
class light_Package;
class CBackend;

class LampVisibility
{
public:
    LampVisibility();
    ~LampVisibility();

    // With the main target, whose depth copy the pass reads.
    void create();
    void destroy();

    // Takes in the answers that came, takes the lamps out of sight out of the frame's package and notes what to ask of the
    // rest and of them. `lights_air`: the lamp shows in the air before the sky too.
    void cull(light_Package& package, bool (*lights_air)(const light&));
    // Asks: the frame's opaque depth is complete, and its copy made (CRenderTarget::copy_depth).
    void test(CBackend& cmd);
    // The lamp goes: no answer finds it.
    void forget(const light* lamp);

private:
    static constexpr u32 Capacity = 1024; // lamps a frame; the ones past it show
    static constexpr u32 Flights = 4;

    struct Asked
    {
        light* lamp;
        Fsphere ball;
    };
    // r3\da_lamp_seen.cs
    struct Record
    {
        u32 first, last; // the rectangle's pixels, y in the high half
        float nearest;
        u32 air;
        Fvector4 ball; // in view space, with the radius
    };
    struct Flight
    {
        xr_vector<Asked> lamps;
        Fvector eye{};
        u32 frame{};
        bool under_way{};
    };

    struct Gpu; // the pass and its buffers

    void take_answers();

    Flight m_flights[Flights];
    u32 m_next{}; // the flight to ask with, the oldest one
    xr_vector<Asked> m_asked;
    xr_vector<Record> m_records;
    xr_unique_ptr<Gpu> m_gpu; // none: every lamp shows
};
} // namespace xray::render
