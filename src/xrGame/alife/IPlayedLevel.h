// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The level that is played, as the simulation of the world and the server beneath it see it.
#pragma once

#include "base/alife_space.h"

struct GameEvent;
struct LevelRestart;
struct SpawnNotice;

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
#ifdef DEBUG
    // The object is on the level, though the simulation holds it for one that is not; all of the objects go to the log.
    [[nodiscard]] virtual bool ShowsUnexpected(u16 object_id) = 0;
#endif

protected:
    ~IPlayedLevel() = default;
};

// nullptr between levels.
[[nodiscard]] IPlayedLevel* played_level();
