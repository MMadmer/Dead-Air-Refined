// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include <variant>

#include "ContactRules.h"
#include "PhysicsContact.h"
#include "xrCommon/xr_vector.h"

// How the shapes of a body meet others, and who hears of it.
struct SPHContactOwner
{
    SPHContactRules rules;
    xr_vector<ContactEventFun*> listeners;
};

// What the bodies have met in a step. It is kept in the order it happened in and told once the step is over, when those
// who listen may do with the world whatever they want.
class CPHContactEvents
{
public:
    void add(ContactEventFun* listener, const SPHContactEvent& contact) { m_kept.push_back(Shapes{listener, contact}); }
    void add(ContactCallbackFun* listener, const SPHLevelContact& contact) { m_kept.push_back(Level{listener, contact}); }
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
    using Event = std::variant<Shapes, Level>;

    xr_vector<Event> m_kept;
    xr_vector<Event> m_told;
    bool m_telling{};
};
