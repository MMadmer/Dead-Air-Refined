// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The level that is played, as the simulation of the world and the server beneath it see it.
#pragma once

#include "base/alife_space.h"

struct GameEvent;
struct LevelRestart;
struct SpawnNotice;
class CSE_ALifeTraderAbstract;

class IPlayedLevel
{
public:
    // The server's answers.
    virtual void Hear(const GameEvent& event) = 0;
    virtual void Hear(const SpawnNotice& spawn) = 0;
    virtual void Hear(const LevelRestart& restart) = 0;

    [[nodiscard]] virtual ALife::_TIME_ID GetGameTime() = 0;
    virtual void OnAlifeSimulatorUnLoaded() = 0;
    // The object is gone from the world: nothing on the map shows it.
    virtual void ForgetMarksOf(u16 object_id) = 0;
    // The entity of an item learns what the item is now, out of the turn its state has.
    virtual void TellItem(u16 object_id) = 0;
    // The character of a person who is online learns his rank and his reputation of his record; with `joined` his
    // community too.
    virtual void TellPerson(const CSE_ALifeTraderAbstract& person, bool joined) = 0;

protected:
    ~IPlayedLevel() = default;
};

// nullptr between levels.
[[nodiscard]] IPlayedLevel* played_level();
