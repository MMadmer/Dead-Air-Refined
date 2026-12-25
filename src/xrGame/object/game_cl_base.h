#pragma once

#include "base/alife_space.h"

class CGameUI;

// The player's half of the game. The world's clock is the server's.
class game_cl_GameState
{
public:
    [[nodiscard]] CGameUI* createGameUI() const;
    void OnDifficultyChanged() const;

    [[nodiscard]] ALife::_TIME_ID GetStartGameTime() const;
    [[nodiscard]] ALife::_TIME_ID GetGameTime() const;
    [[nodiscard]] float GetGameTimeFactor() const;
    void SetGameTimeFactor(float time_factor);
    void SetGameTimeFactor(ALife::_TIME_ID game_time, float time_factor);
};

enum ESingleGameDifficulty : u32
{
    egdNovice = 0,
    egdStalker = 1,
    egdVeteran = 2,
    egdMaster = 3,
    egdCount
};

extern ESingleGameDifficulty g_SingleGameDifficulty;
extern const xr_token difficulty_type_token[];

// Whether the session under way is a game: false in the main menu.
[[nodiscard]] bool IsGameTypeSingle() noexcept;
