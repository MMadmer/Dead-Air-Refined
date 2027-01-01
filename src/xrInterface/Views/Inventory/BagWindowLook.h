// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the windows of the bag and of a container share (configs\engine\bag_window.ltx).
#pragma once

#include "xrCore/Tuning.h"

struct BagWindowLook
{
    u32 sounds_apart, card_push;
    float card_edge;
    Fvector2 menu, trash_sign;
    shared_str trash_picture;
    void Read(const Tuning::Section& in)
    {
        in(sounds_apart, "sounds_apart");
        in(card_push, "card_push");
        in(card_edge, "card_edge");
        in(menu, "menu");
        in(trash_sign, "trash_sign");
        in(trash_picture, "trash_picture");
    }
};
inline const Tuning::Table<BagWindowLook> g_bag_window_look{"engine_bag_window"};
