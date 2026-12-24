// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "xrCore/xr_types.h"

using CLClassBits = u32;
using CGID = u32;

// Of the bodies that pass through each other, for as long as the world lives.
CGID RegisterGroup();
void forget_groups();

// Which bodies meet: the classes a body is of and, one bit above each of them, the classes it passes through.
enum ECollideClass : CLClassBits
{
    cbNCGroupObject = 1 << 0, // passes through what is of its own group
    cbNCStatic = 1 << 1, // passes through the level
    cbClassDynamic = 1 << 2,
    cbNCClassDynamic = 1 << 3,
    cbClassCharacter = 1 << 4,
    cbNCClassCharacter = 1 << 5,
    cbClassSmall = 1 << 6,
    cbNCClassSmall = 1 << 7,
    cbClassRagDoll = 1 << 8,
    cbNCClassRagDoll = 1 << 9,
    cbClassAnimated = 1 << 10, // moved by an animation
    cbNCClassAnimated = 1 << 11,
};
constexpr u32 collide_class_count = 12; // bits in use
constexpr CLClassBits collide_classes = cbClassDynamic | cbClassCharacter | cbClassSmall | cbClassRagDoll | cbClassAnimated;

constexpr bool classes_collide(CLClassBits classes1, CGID group1, CLClassBits classes2, CGID group2)
{
    const bool one_group = (classes1 & classes2 & cbNCGroupObject) && group1 == group2;
    const CLClassBits passed1 = classes1 >> 1 & collide_classes, passed2 = classes2 >> 1 & collide_classes;
    return !one_group && !(passed1 & classes2) && !(passed2 & classes1);
}

constexpr bool classes_collide_level(CLClassBits classes) { return !(classes & cbNCStatic); }

// What a body of the game is of, and what it passes through.
struct SPHCollideClasses
{
    CLClassBits bits{cbClassDynamic};
    CGID group{};

    bool has(CLClassBits asked) const { return bits & asked; }
    void join_group(CGID joined)
    {
        bits |= cbNCGroupObject;
        group = joined;
    }
};

constexpr bool classes_collide(const SPHCollideClasses& one, const SPHCollideClasses& other)
{
    return classes_collide(one.bits, one.group, other.bits, other.group);
}
