// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The legs of a person by the way he goes: which clip and which moment of it carry him along his way and fit the feet he is
// shown with. His manager of animation asks each frame, a pass of its own before the poses searches for everybody at once
// ("matches" of the frame's table), and what is found is started in the same frame, on the game's thread.
#pragma once

#include "creature/way_ahead.h"
#include "Include/xrRender/animation_motion.h"

#include <memory>

class CAI_Stalker;
class IKinematicsAnimated;

class StalkerMatcher
{
public:
    // What there are clips of real walking for. Everything else is chosen by the table of the animation manager.
    enum class Set : u8
    {
        None,
        CalmWalk,
        CrouchedRun,
        Count,
    };

    struct Request
    {
        Set set{Set::None};
        Fvector place{};
        float heading{}; // of the body as it is turned now, radians from the axis z to the axis x: the yaw of movement()
        float wanted_heading{};
        float turns{}; // radians a second it may turn with
        Fvector velocity{}; // of the body over the ground, in the world
        way::Ahead ahead;
        way::State state;
        way::Pull pull;
        u32 serial{}; // another one: something else is asked, it is looked for at once and what plays has no advantage
    };

    struct Choice
    {
        MotionID motion;
        float starts{}; // seconds of the clip
        bool in_place{}; // the clip travels: its own way is taken out of it
    };

    explicit StalkerMatcher(CAI_Stalker& stalker);
    ~StalkerMatcher();

    // The model is another one: its clips are looked for anew.
    void model(IKinematicsAnimated* skeleton);
    // Whether the model has clips for the set. Its clips are looked through in the background: false for the first seconds.
    bool has(Set set) const;
    // Each frame. Until something better is found the legs keep the clip they have.
    void ask(const Request& request);
    // Nobody asks: a script, a smart cover or a stand has the legs.
    void rest();

private:
    friend class Matches;
    struct Memory;
    std::unique_ptr<Memory> m_memory;
};

// The pass, declared in the table of the frame.
void run_matches();
