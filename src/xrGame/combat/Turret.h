// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Two hinges that turn a gun after its target: the tower goes round, and the barrel that sits on it goes up and down.
// Everything is told in the space of what the turret stands on, so the platform may lean and roll as it likes.
#pragma once

#include "xrCore/xrCore.h"

#include <optional>
#include "xrEngine/Feel_Touch.h"

namespace combat
{
// A bone that turns about one of its axes.
struct Hinge
{
    // The bone's pose when nothing turns it, in the platform's space.
    Fmatrix rest{Fidentity};
    // How far the joint turns, as the skeleton says it: about the axis the other way round.
    Fvector2 limits{-PI, PI};
};

// How a turret turns: the further from its target, the faster, and never further behind it than a `slack` of less than PI.
struct Slew
{
    float slowest{}; // rad/s
    float fastest{}; // rad/s, at the distance `slack`
    float slack{PI};
};

class Turret
{
public:
    // How far the hinges are turned from their rest: the barrel about its x, the tower about its y.
    struct Angles
    {
        float pitch{};
        float heading{};

        Fvector direction() const { return Fvector().setHP(-heading, -pitch); }
    };

    Turret() = default;
    // The barrel is carried by the tower.
    Turret(const Hinge& barrel, const Hinge& tower, const Slew& slew);

    // Where it should point. A target in the hinge itself leaves it as it was.
    void aim_along(const Fvector& direction) { aim(direction, false); }
    void aim_at(const Fvector& point) { aim(point, true); }
    void aim_ahead();

    void turn(float dt);

    // The angles now and the ones it is turning to.
    const Angles& now() const { return m_now; }
    const Angles& wish() const { return m_wish; }

    // The target lies within the limits of both hinges.
    bool reaches() const { return m_reaches; }
    // The same of a point it is not aimed at.
    bool can_reach(const Fvector& point) const;
    // Neither hinge is further than `tolerance` from where it turns to.
    bool on_target(float tolerance) const;
    // The angle between the barrel and the way it is turning to.
    float off_target() const;

    const Hinge& barrel() const { return m_barrel; }
    const Hinge& tower() const { return m_tower; }

private:
    struct Turned
    {
        Angles angles; // the nearest to the target there are
        bool reaches;
    };

    void aim(const Fvector& target, bool is_point);
    // Nothing for a target in the hinge itself.
    std::optional<Turned> turned_to(const Fvector& target, bool is_point) const;
    float turned(float angle, float wish, const Hinge& hinge, float dt) const;

    Hinge m_barrel, m_tower;
    Fmatrix m_to_tower{Fidentity};  // from the platform into the tower at rest
    Fmatrix m_to_barrel{Fidentity}; // from the tower into the barrel at rest
    Slew m_slew;
    Angles m_now, m_wish;
    bool m_reaches{true};
};
} // namespace combat
