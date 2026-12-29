// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "SolverTouch.h"

#include <memory>

namespace Solver
{
class World;

// Forms that walk by the will of their owner, with any up: swept over the level and over the bodies that stand or are
// led, they slide along what holds them and climb what is no higher than a step. The free bodies they meet as one of
// them, by the body in the world the walker belongs to (World::carry): the two act on each other there by their masses.
// Like the world, it is called by one thread at a time and never from inside a step.
class Walker
{
public:
    // The classes and the rules are those of the body, which outlives the walker. The body itself passes through the
    // level; the walker meets it. The first of the parts is the foot.
    Walker(World& world, BodyId body, std::span<const Part> parts);
    ~Walker();

    Walker(const Walker&) = delete;
    Walker& operator=(const Walker&) = delete;

    void reshape(std::span<const Part> parts);
    // The origin of the parts and the direction of their axis y. At once, whatever is there.
    void stand(const Fvector& at, const Fvector& up);
    Fvector place() const;

    struct Way
    {
        Fvector by{}; // through the free bodies, by which the body in the world got in the step
        Fvector velocity{}; // it went with
        Fvector wish{}; // it would have gone with, had it stood among nothing: what climbs may stand at an edge already
        float step{}; // the highest it may climb onto; none: it only slides
        float free_step{}; // and onto what may be moved
        float reach{}; // how far under itself it looks for the ground it holds on to
    };
    // One step. True when it climbed: the way then goes on as if nothing stood in it.
    bool walk(const Way& way);
    // For one that has not come here by a step: it stays, and meets the free bodies too, of which the world tells in its
    // own step alone.
    void look();
    // What it stands among since it last went or looked, what lets it through too. The first side is the walker.
    std::span<const Touch> touches() const;

    // How high it has to rise over a place, and how far it then gets along `ahead`, to stand on something there. `least`
    // is as far as that has to be, `drop` as deep under the place. `parts` are those of another form it may take.
    struct Over
    {
        float rise;
        float ahead;
    };
    std::optional<Over> over(
        const Fvector& from, const Fvector& ahead, float least, float highest, float drop, std::span<const Part> parts = {}) const;

    // The nearest thing that would hold a ball on its way, of those the walker is held by.
    bool feel(const Fvector& from, const Fvector& way, float radius, Touch& met) const;

private:
    struct Inside;
    std::unique_ptr<Inside> m_inside;
};
} // namespace Solver
