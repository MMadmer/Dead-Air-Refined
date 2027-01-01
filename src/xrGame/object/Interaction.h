// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What an object of the level offers a player who looks at it: CGameObject::interaction() says it, InteractionFocus asks.
#pragma once

#include "xrCore/Tuning.h"
#include "xrCore/xrstring.h"

// configs\engine\use_key.ltx
struct UseKey
{
    float arm_reach; // metres from the eyes

    void Read(const Tuning::Section& in) { in(arm_reach, "arm_reach", 0.f); }
};
inline const Tuning::Table<UseKey> g_use_key{"engine_use_key"};

struct Interaction
{
    // What the Use key does besides telling the object and its scripts.
    enum class Kind : u8
    {
        None,
        Box, // opens what lies in it
        Talk,
        Body, // searches a dead one
        Seat,
        Item, // the item the hands would take is told by InteractionFocus::Item()
    };

    Kind kind{Kind::None};
    // A string id, or a text of a script. No value: nothing is shown.
    shared_str tip;
    // Metres from the eyes.
    float reach{g_use_key->arm_reach};
};
