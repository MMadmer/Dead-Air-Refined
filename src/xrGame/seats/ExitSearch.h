// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/_fbox.h"

#include <span>
#include "xrEngine/Feel_Touch.h"

// What stands around an object somebody leaves.
class ExitRoom
{
public:
    // Whether a body fits at the point or right beside it, and where its feet are then: on the ground under it.
    virtual bool stands(const Fvector& point, Fvector& feet) const = 0;
    // No wall between the two.
    virtual bool passes(const Fvector& from, const Fvector& to) const = 0;

protected:
    ~ExitRoom() = default;
};

// Where somebody who leaves a seat gets out: at the first of the points named for it that has room for him, else beside
// the object - on his own side first, then further round it and further off -, else on top of it. Looks at the room only
// through the interface.
struct ExitSearch
{
    Fmatrix object; // its place
    Fbox bounds; // its size, in its own frame
    Fvector from; // the middle of the one who sits
    float radius; // of his body
    float middle; // his middle over his feet
    std::span<const Fvector> named; // in the world, the best first

    bool find(const ExitRoom& room, Fvector& feet) const;
};
