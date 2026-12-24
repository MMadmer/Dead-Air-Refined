// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What an object of the level offers a player who looks at it: CGameObject::interaction() says it, InteractionFocus asks.
#pragma once

#include "xrCore/xrstring.h"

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

    static constexpr float arm_reach = 2.f;

    Kind kind{Kind::None};
    // A string id, or a text of a script. No value: nothing is shown.
    shared_str tip;
    // Metres from the eyes.
    float reach{arm_reach};
};
