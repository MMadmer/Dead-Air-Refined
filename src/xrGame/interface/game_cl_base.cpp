#include "StdAfx.h"
#include "object/game_cl_base.h"
#include "player/Actor.h"
#include "object/Level.h"
#include "interface/GameUI.h"
#include "alife/game_sv_base.h"
#include "alife/xrServer.h"
#include "xrEngine/gametype_chooser.h"
#include "xrEngine/IGame_Persistent.h"

ESingleGameDifficulty g_SingleGameDifficulty = egdStalker;

extern const xr_token difficulty_type_token[] = {
    {"gd_novice", egdNovice}, {"gd_stalker", egdStalker}, {"gd_veteran", egdVeteran}, {"gd_master", egdMaster}, {nullptr, 0}};

bool IsGameTypeSingle() noexcept { return g_pGamePersistent->GameType() == eGameIDSingle; }

namespace
{
// Gone while the level is being taken down.
game_sv_GameState* server_game() { return Level().Server ? Level().Server->GetGameState() : nullptr; }
} // namespace

CGameUI* game_cl_GameState::createGameUI() const
{
    CGameUI* ui = xr_new<CGameUI>();
    ui->Load();
    return ui;
}

void game_cl_GameState::OnDifficultyChanged() const { Actor()->OnDifficultyChanged(); }

ALife::_TIME_ID game_cl_GameState::GetStartGameTime() const
{
    const game_sv_GameState* server = server_game();
    return server ? server->GetStartGameTime() : 0;
}

ALife::_TIME_ID game_cl_GameState::GetGameTime() const
{
    const game_sv_GameState* server = server_game();
    return server ? server->GetGameTime() : 0;
}

float game_cl_GameState::GetGameTimeFactor() const
{
    const game_sv_GameState* server = server_game();
    return server ? server->GetGameTimeFactor() : 0.f;
}

void game_cl_GameState::SetGameTimeFactor(float time_factor)
{
    if (game_sv_GameState* server = server_game())
        server->SetGameTimeFactor(time_factor);
}

void game_cl_GameState::SetGameTimeFactor(ALife::_TIME_ID game_time, float time_factor)
{
    if (game_sv_GameState* server = server_game())
        server->SetGameTimeFactor(game_time, time_factor);
}
