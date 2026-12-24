#pragma once

#include "xrCore/Animation/AnimationBlendSettings.hpp"
#include "xrCore/Animation/Blends.h"
#include "animation_motion.h"
#include "xrCore/Animation/SkeletonMotions.hpp" // PlayCallback XXX: fwd. decl. it instead?

//*** Run-time Blend definition *******************************************************************

class CBlend
{
public:
    enum ECurvature : u32
    {
        eAccrue,
        eFalloff,
    };

    // What the time that passed brought a motion to.
    enum class Step : u8
    {
        Plays,
        Ended, // it came to its end and is to say so
        Gone, // it has faded away
    };

public:
    float blendAmount{};
    float timeCurrent{};
    float timeTotal{};
    MotionID motionID;
    u16 bone_or_part{}; // startup parameters
    u8 channel{};
    bool effect{}; // it rises to its power and falls at once, at the pace of its own speed

private:
    ECurvature blend{eAccrue};

public:
    float blendAccrue{}; // increasing
    float blendFalloff{}; // decreasing
    float blendPower{};
    float speed{};

    bool playing{};
    bool stop_at_end_callback{};
    bool stop_at_end{};
    bool fall_at_end{};
    bool end_untold{}; // it came to its end, and its callback is yet to hear of it

    PlayCallback Callback{};
    void* CallbackParam{};

    Step advance(float seconds);

    ECurvature blend_state() const { return blend; }
    void set_accrue_state() { blend = eAccrue; }
    void set_falloff_state() { blend = eFalloff; }

private:
    bool run(float seconds); // true when a motion that stops at its end stands there
};

class IBlendDestroyCallback
{
public:
    // The motion is over: the reference tells which it was and no more.
    virtual void BlendDestroy(const BlendRef& motion) = 0;
};
