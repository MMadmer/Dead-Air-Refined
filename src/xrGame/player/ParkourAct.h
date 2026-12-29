// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A motion of the parkour while the player is in it, and what is left of it in his pose and his view afterwards. Nothing of
// it is saved.
#pragma once

#include "player/Parkour.h"

struct ParkourAct
{
    enum class Kind : u8
    {
        None,
        Obstacle,
        Slide,
    };

    static constexpr float begins_in = 0.14f; // seconds until the pose is that of the motion alone
    static constexpr float leaves_in = 0.2f; // and until there is nothing of it

    Kind kind{Kind::None};
    float time{};
    u32 began{}; // of the clock the clip of the hands goes by

    const ParkourMove* move{};
    ObstacleMotion::Place place;
    float seconds{1.f};
    Stance ends{Stance::Upright};
    size_t heard{}; // of its events
    Fmatrix from{Fidentity}; // at his feet as it began, ahead is the way
    Fvector off{}; // from where the motion begins to where he stood, in that frame
    Fvector room{}; // the last place on the way where he had room
    float looks_in{}; // seconds until the way is looked at again

    float speed{}; // of a slide

    // The view was so far from where the motion has it, or the other way round after it.
    Fvector eye_off{};
    float eye_left{};

    BodyPose last; // before his feet, as it was shown in the end
    float left{};
    float came_with{}; // metres a second along the way, of who sprinted as it began

    bool GoesOn() const { return kind != Kind::None; }
    bool HasHands() const { return kind == Kind::Obstacle && move->hands.size(); }
    float Share() const { return _min(place.entered + time / seconds, 1.f); }
    // How much of where he stood is left.
    float Late() const { return 1.f - motion::rises(time, 0.f, begins_in); }
};
