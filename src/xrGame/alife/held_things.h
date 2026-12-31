// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCommon/xr_vector.h"

class CALifeObjectRegistry;
class CSE_ALifeDynamicObject;

// Who holds what in the simulation: a person and a box hold items, and an item that is a container holds others
// (alife/container_rules.h).
struct HeldThing
{
    CSE_ALifeDynamicObject* thing;
    CSE_ALifeDynamicObject* holder;
};

// Every item the holder has, however deep: a holder stands before what it holds.
[[nodiscard]] xr_vector<HeldThing> things_of(const CALifeObjectRegistry& world, CSE_ALifeDynamicObject& holder);

// Who has the thing in the end; itself when nobody does. Where he stands, the thing is.
[[nodiscard]] CSE_ALifeDynamicObject& outermost_holder(
    const CALifeObjectRegistry& world, CSE_ALifeDynamicObject& thing);

// Whether what lies in an item may lie there by the rules of now: the item is a container, the thing is of a kind and a
// size it takes, and is not one too many. The weight is not asked: a thing may have grown heavier inside.
[[nodiscard]] bool may_stay_inside(
    const CALifeObjectRegistry& world, const CSE_ALifeDynamicObject& container, const CSE_ALifeDynamicObject& thing);
