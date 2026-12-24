#pragma once

#include "pure.h"
#include "EngineAPI.h"
#include "EventAPI.h"
#include "Frame/FrameSchedule.h"
#include "Profile/History.h"
#include "Profile/Trace.h"
#include "xrSheduler.h"
#include "xrSound/Sound.h"

// TODO: this should be in render configuration
#define R__NUM_SUN_CASCADES         (3u) // csm/s.ligts
// Was 1. The sibling engine measured the light phase: ~120 shadowed-lamp walks over 4 parallel
// contexts run as 31 waves with 30 allocation misses, and waiting on lists was the costliest part
// of the phase. The sun cascades take three contexts; everything else goes to the lamps, so five
// aux contexts make eight parallel ones (ported from cfc1f78, frame 5.27 -> 5.02 ms there).
// The G-buffer's moving objects take three more while the sun, the rain and the grass hold theirs.
// Note: this macro sizes vis_data::marker inside every visual - a full rebuild is required.
#define R__NUM_AUX_CONTEXTS         (8u) // rain/s.lights/G-buffer's moving objects
#define R__NUM_PARALLEL_CONTEXTS    (R__NUM_SUN_CASCADES + R__NUM_AUX_CONTEXTS)
#define R__NUM_CONTEXTS             (R__NUM_PARALLEL_CONTEXTS + 1/* imm */)

class CEngine final : public IEventReceiver
{
    EVENT eQuit;

public:
    xray::frame::Schedule Frame;
    CEventAPI Event;
    CSheduler Sheduler;
    CSoundManager Sound;
    xray::profile::History History;
    xray::profile::Tracer Tracer;

    void Initialize();
    void Destroy();

    void OnEvent(EVENT E, u64 P1, u64 P2) override;

    CEngine();
    ~CEngine();
};

extern CEngine Engine;
