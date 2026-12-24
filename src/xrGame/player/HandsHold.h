// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The hands of the player taken by a member of whoever needs them: given back by his word or with him.
#pragma once

#include "player/HandsDirector.h"

class HandsHold
{
public:
    HandsHold() = default;
    HandsHold(const HandsHold&) = delete;
    HandsHold& operator=(const HandsHold&) = delete;
    ~HandsHold() { give_back(); }

    // Nothing more when they are taken already.
    void take(const hands::Request& request);
    void give_back();

    explicit operator bool() const { return m_ticket != 0; }

private:
    u32 m_ticket{};
};

// Of the player of this level; null where there is no level.
hands::Director* player_hands();
