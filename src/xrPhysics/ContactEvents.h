// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <variant>

#include "ContactRules.h"
#include "PhysicsContact.h"
#include "xrCommon/xr_vector.h"

class CPHCharacter;
class CPHElement;
namespace Solver
{
class World;
}

// A body of the solver as the game knows it (Solver::BodyDesc::owner): how it meets others, whose it is and who hears
// of what it meets.
struct SPHContactOwner
{
    SPHContactRules rules;
    xr_vector<ContactEventFun*> listeners;
    ContactCallbackFun* level_listener{};
    IPhysicsShellHolder* holder{};
    // One of the two, or none for a thing that stands until it breaks.
    CPHElement* element{};
    CPHCharacter* character{};
};

// What the bodies have met in a step. It is kept in the order it happened in and told once the step is over, when those
// who listen may do with the world whatever they want.
class CPHContactEvents
{
public:
    void add(ContactEventFun* listener, const SPHContactEvent& contact) { m_kept.push_back(Shapes{listener, contact}); }
    void add(ContactCallbackFun* listener, const SPHLevelContact& contact) { m_kept.push_back(Level{listener, contact}); }
    // What the bodies of the solver met in its last step.
    void add(const Solver::World& bodies);
    void tell();
    void clear() { m_kept.clear(); }

private:
    struct Shapes
    {
        ContactEventFun* listener;
        SPHContactEvent contact;
    };
    struct Level
    {
        ContactCallbackFun* listener;
        SPHLevelContact contact;
    };
    // A thing that stands was touched, and has heard of all of it.
    struct Touched
    {
        IPhysicsShellHolder* holder;
    };
    using Event = std::variant<Shapes, Level, Touched>;

    static void pass_on(const Shapes& met) { met.listener(met.contact); }
    static void pass_on(const Level& met) { met.listener(met.contact); }
    static void pass_on(const Touched& met);

    xr_vector<Event> m_kept;
    xr_vector<Event> m_told;
    bool m_telling{};
};
