// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The Lua names of the multiplayer, which the engine no longer has. A script may still name them - the stock main menu
// does - so each stays a class a script can construct and derive from, whose methods do nothing.

#include "pch_script.h"

#include "interface/MainMenu.h"
#include "script/ScriptXMLInit.h"
#include "base/game_base_space.h"
#include "base/xrMessages.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrUICore/XML/UIXmlInitBase.h"

void _attach_child(CUIWindow* child, CUIWindow* parent);

namespace
{
using namespace luabind;

template <size_t Id>
struct Inert
{
    Inert() = default;
    Inert(const object&, const object&) {}
    virtual ~Inert() = default;
};

struct ClientGame : Inert<1> {};
struct ClientGameMp : ClientGame {};
struct ClientGameMpScript : ClientGameMp {};
struct ServerGame : Inert<1> {};
struct ServerGameMp : ServerGame {};
struct ServerGameMpScript : ServerGameMp {};
struct ServerDeathmatch : ServerGame {};

template <size_t Id>
struct InertWindow final : CUIWindow
{
    InertWindow() : CUIWindow("retired window") {}
    pcstr GetDebugType() override { return "InertWindow"; }
};

using ServerList = InertWindow<0>;
using MapList = InertWindow<1>;
using MapInfo = InertWindow<2>;

struct Value
{
    pcstr name;
    int value;
};

template <size_t Id>
auto Class(pcstr name)
{
    return class_<Inert<Id>>(name).def(constructor<>());
}

template <typename T, typename Base>
auto Derived(pcstr name)
{
    return class_<T, Base>(name).def(constructor<>());
}

template <size_t Id>
auto Callback(pcstr name)
{
    return Class<Id>(name).def(constructor<object, object>());
}

template <typename Window>
auto WindowClass(pcstr name)
{
    return class_<Window, CUIWindow>(name).def(constructor<>());
}

template <typename Window>
CUIWindow* InitWindow(CScriptXmlInit* self, pcstr path, CUIWindow* parent)
{
    auto* window = xr_new<Window>();
    CUIXmlInit::InitWindow(self->GetXml(), path, 0, window);
    _attach_child(window, parent);
    return window;
}

// The class itself: of the globals, or of the `game` namespace ("game.<name>").
void PushClass(lua_State* L, pcstr name)
{
    static constexpr std::string_view game = "game.";
    if (!std::string_view(name).starts_with(game))
    {
        lua_getglobal(L, name);
        return;
    }
    lua_getglobal(L, "game");
    lua_getfield(L, -1, name + game.size());
    lua_remove(L, -2);
}

// Methods that take anything and answer nothing.
void Methods(lua_State* L, pcstr type, std::initializer_list<pcstr> names)
{
    PushClass(L, type);
    for (pcstr name : names)
    {
        lua_pushcfunction(L, +[](lua_State*) { return 0; });
        lua_setfield(L, -2, name);
    }
    lua_pop(L, 1);
}

// Methods that take anything and always answer the value on top of the stack, which this takes.
void Answers(lua_State* L, pcstr type, std::initializer_list<pcstr> names)
{
    PushClass(L, type);
    for (pcstr name : names)
    {
        lua_pushvalue(L, -2);
        lua_pushcclosure(L, +[](lua_State* state)
        {
            lua_pushvalue(state, lua_upvalueindex(1));
            return 1;
        }, 1);
        lua_setfield(L, -2, name);
    }
    lua_pop(L, 2);
}

void Values(lua_State* L, pcstr type, std::initializer_list<Value> values)
{
    PushClass(L, type);
    for (const auto& [name, value] : values)
    {
        lua_pushinteger(L, value);
        lua_setfield(L, -2, name);
    }
    lua_pop(L, 1);
}

// The menu's getter that answers one object of a class.
void MenuAnswers(lua_State* L, pcstr getter, pcstr type)
{
    lua_getglobal(L, type);
    lua_call(L, 0, 1);
    Answers(L, "CMainMenu", { getter });
}

// A derived class takes the methods its base has at that moment, so every level is complete before the next one.
void RegisterGame(lua_State* L)
{
    module(L)[Class<0>("GAME_TYPE"), Class<1>("game_GameState"), Class<2>("game_PlayerState"), Class<3>("SZoneMapEntityData"),
        Class<4>("ZoneMapEntities"), Class<5>("RPoint")];
    module(L, "game")[Class<6>("game_player_flags"), Class<7>("game_phases"), Class<8>("game_messages")];
    Methods(L, "game_GameState", { "Type", "Phase", "Round", "StartTime" });
    Methods(L, "game_PlayerState",
        { "testFlag", "setFlag", "resetFlag", "getName", "setName", "clear", "net_Export", "net_Import" });
    Methods(L, "ZoneMapEntities", { "push_back" });

    module(L)[Derived<ClientGame, Inert<1>>("game_cl_GameState")];
    module(L, "game")[Derived<ServerGame, Inert<1>>("game_sv_GameState")];
    Methods(L, "game.game_sv_GameState",
        { "get_eid", "get_id", "get_name_id", "get_player_name_id", "get_players_count", "get_id_2_eid", "get_option_i",
            "get_option_s", "u_EventSend", "GenerateGameMessage", "getRP", "getRPcount" });

    module(L)[Derived<ClientGameMp, ClientGame>("game_cl_mp"), Derived<ServerGameMp, ServerGame>("game_sv_mp"), Derived<ServerDeathmatch, ServerGame>("game_sv_Deathmatch")];
    Methods(L, "game_sv_mp", { "KillPlayer", "SendPlayerKilledMessage", "signal_Syncronize" });
    Methods(L, "game_sv_Deathmatch", { "GetTeamData", "type_name" });

    module(L)[Derived<ClientGameMpScript, ClientGameMp>("game_cl_mp_script"), Derived<ServerGameMpScript, ServerGameMp>("game_sv_mp_script")];
    Methods(L, "game_cl_mp_script",
        { "CommonMessageOut", "GetPlayersCount", "GetObjectByGameID", "GetPlayerByOrderID", "GetClientIDByOrderID",
            "GetLocalPlayer", "EventGen", "GameEventGen", "EventSend", "StartStopMenu", "StartMenu", "StopMenu",
            "GetRoundTime", "CanBeReady", "Init", "OnKeyboardPress", "OnKeyboardRelease", "net_import_state",
            "shedule_Update", "FillMapEntities", "TranslateGameMessage", "createPlayerState", "createGameUI" });
    Methods(L, "game_sv_mp_script",
        { "GetTeamData", "SpawnPlayer", "switch_Phase", "SetHitParams", "GetHitParamsPower", "GetHitParamsImpulse",
            "type_name", "Update", "OnEvent", "Create", "OnPlayerHitPlayer", "OnRoundStart", "OnRoundEnd",
            "net_Export_State", "createPlayerState" });

    Values(L, "GAME_TYPE",
        { { "GAME_UNKNOWN", 0 }, { "GAME_DEATHMATCH", 1 << 1 }, { "GAME_TEAMDEATHMATCH", 6 }, { "GAME_ARTEFACTHUNT", 7 },
            { "eGameIDDeathmatch", 1 << 1 }, { "eGameIDTeamDeathmatch", 1 << 2 }, { "eGameIDArtefactHunt", 1 << 3 },
            { "eGameIDCaptureTheArtefact", 1 << 4 } });

#define VALUE(name) { #name, int(name) }
    Values(L, "game.game_player_flags",
        { VALUE(GAME_PLAYER_FLAG_LOCAL), VALUE(GAME_PLAYER_FLAG_READY), VALUE(GAME_PLAYER_FLAG_VERY_VERY_DEAD),
            VALUE(GAME_PLAYER_FLAG_SPECTATOR), VALUE(GAME_PLAYER_FLAG_SCRIPT_BEGINS_FROM) });
    Values(L, "game.game_phases",
        { VALUE(GAME_PHASE_NONE), VALUE(GAME_PHASE_INPROGRESS), VALUE(GAME_PHASE_PENDING), VALUE(GAME_PHASE_TEAM1_SCORES),
            VALUE(GAME_PHASE_TEAM2_SCORES), VALUE(GAME_PHASE_TEAMS_IN_A_DRAW), VALUE(GAME_PHASE_SCRIPT_BEGINS_FROM) });
    Values(L, "game.game_messages",
        { VALUE(GAME_EVENT_PLAYER_READY), { "GAME_EVENT_PLAYER_CHANGE_TEAM", int(GAME_EVENT_PLAYER_GAME_MENU) },
            VALUE(GAME_EVENT_PLAYER_KILL), VALUE(GAME_EVENT_PLAYER_BUY_FINISHED),
            { "GAME_EVENT_PLAYER_CHANGE_SKIN", int(GAME_EVENT_PLAYER_GAME_MENU) }, VALUE(GAME_EVENT_PLAYER_CONNECTED),
            VALUE(GAME_EVENT_PLAYER_DISCONNECTED), VALUE(GAME_EVENT_PLAYER_KILLED), VALUE(GAME_EVENT_PLAYER_JOIN_TEAM),
            VALUE(GAME_EVENT_ROUND_STARTED), VALUE(GAME_EVENT_ROUND_END), VALUE(GAME_EVENT_ARTEFACT_SPAWNED),
            VALUE(GAME_EVENT_ARTEFACT_DESTROYED), VALUE(GAME_EVENT_ARTEFACT_TAKEN), VALUE(GAME_EVENT_ARTEFACT_DROPPED),
            VALUE(GAME_EVENT_ARTEFACT_ONBASE), VALUE(GAME_EVENT_PLAYER_ENTER_TEAM_BASE),
            VALUE(GAME_EVENT_PLAYER_LEAVE_TEAM_BASE), VALUE(GAME_EVENT_BUY_MENU_CLOSED), VALUE(GAME_EVENT_TEAM_MENU_CLOSED),
            VALUE(GAME_EVENT_SKIN_MENU_CLOSED), VALUE(GAME_EVENT_SCRIPT_BEGINS_FROM) });
#undef VALUE
}

void RegisterOnline(lua_State* L)
{
    module(L)[Class<20>("login_manager"), Class<21>("profile"), Class<22>("account_manager"), Class<23>("profile_store"),
        Class<24>("award_data"), Class<25>("award_pair_t"), Class<26>("best_scores_pair_t"), Class<27>("demo_info"),
        Class<28>("demo_player_info"), Class<29>("Patch_Dawnload_Progress"), Class<30>("SServerFilters"),
        Callback<31>("suggest_nicks_cb"), Callback<32>("account_operation_cb"), Callback<33>("account_profiles_cb"),
        Callback<34>("found_email_cb"), Callback<35>("login_operation_cb"), Callback<36>("store_operation_cb"),
        Callback<37>("connect_error_cb"), WindowClass<ServerList>("CServerList"), WindowClass<MapList>("CUIMapList"),
        WindowClass<MapInfo>("CUIMapInfo")];

    // nobody is logged in: get_current_profile answers nil, and the lists are empty
    Methods(L, "login_manager",
        { "login", "stop_login", "login_offline", "logout", "set_unique_nick", "stop_setting_unique_nick",
            "save_email_to_registry", "save_password_to_registry", "save_remember_me_to_registry", "save_nick_to_registry",
            "get_current_profile", "forgot_password" });
    lua_pushliteral(L, "");
    Answers(L, "login_manager", { "get_email_from_registry", "get_password_from_registry", "get_nick_from_registry" });
    lua_pushboolean(L, false);
    Answers(L, "login_manager", { "get_remember_me_from_registry" });

    lua_pushliteral(L, "");
    Answers(L, "profile", { "unique_nick" });
    lua_pushboolean(L, false);
    Answers(L, "profile", { "online" });

    Methods(L, "account_manager",
        { "suggest_unique_nicks", "stop_suggest_unique_nicks", "create_profile", "delete_profile", "get_account_profiles",
            "stop_fetching_account_profiles", "search_for_email", "stop_searching_email" });
    lua_pushboolean(L, false);
    Answers(L, "account_manager",
        { "is_get_account_profiles_active", "verify_unique_nick", "verify_email", "verify_password", "is_email_searching_active" });
    lua_pushliteral(L, "");
    Answers(L, "account_manager", { "get_verify_error_descr" });
    // an iterator of a generic `for` that ends at once
    lua_pushcfunction(L, +[](lua_State*) { return 0; });
    Answers(L, "account_manager", { "get_suggested_unicks", "get_found_profiles" });

    Methods(L, "profile_store", { "load_current_profile", "stop_loading" });
    lua_pushcfunction(L, +[](lua_State*) { return 0; });
    Answers(L, "profile_store", { "get_awards", "get_best_scores" });
    Values(L, "profile_store",
        { { "at_award_massacre", 0 }, { "at_awards_count", 30 }, { "bst_kills_in_row", 0 }, { "bst_kinife_kills_in_row", 1 },
            { "bst_backstabs_in_row", 2 }, { "bst_head_shots_in_row", 3 }, { "bst_eye_kills_in_row", 4 },
            { "bst_bleed_kills_in_row", 2 }, { "bst_explosive_kills_in_row", 3 }, { "bst_score_types_count", 7 } });

    lua_pushliteral(L, "");
    Answers(L, "demo_info", { "get_map_name", "get_map_version", "get_game_type", "get_game_score", "get_author_name" });
    lua_pushinteger(L, 0);
    Answers(L, "demo_info", { "get_players_count" });
    Methods(L, "demo_info", { "get_player" });
    lua_pushliteral(L, "");
    Answers(L, "demo_player_info", { "get_name" });
    lua_pushinteger(L, 0);
    Answers(L, "demo_player_info", { "get_frags", "get_deaths", "get_artefacts", "get_spots", "get_team", "get_rank" });

    lua_pushboolean(L, false);
    Answers(L, "Patch_Dawnload_Progress", { "GetInProgress" });
    lua_pushliteral(L, "");
    Answers(L, "Patch_Dawnload_Progress", { "GetStatus", "GetFlieName" });
    lua_pushnumber(L, 0);
    Answers(L, "Patch_Dawnload_Progress", { "GetProgress" });

    for (pcstr callback : { "suggest_nicks_cb", "account_operation_cb", "account_profiles_cb", "found_email_cb",
             "login_operation_cb", "store_operation_cb", "connect_error_cb" })
        Methods(L, callback, { "bind", "clear" });
}

void RegisterWindows(lua_State* L)
{
    Methods(L, "CServerList",
        { "SetConnectionErrCb", "ConnectToSelected", "SetFilters", "SetPlayerName", "RefreshList", "RefreshQuick",
            "ShowServerInfo", "NetRadioChanged", "SetSortFunc" });
    Values(L, "CServerList", { { "ece_unique_nick_not_registred", 1 }, { "ece_unique_nick_expired", 2 } });
    Methods(L, "CUIMapList",
        { "SetWeatherSelector", "SetModeSelector", "OnModeChange", "LoadMapList", "SaveMapList", "SetServerParams",
            "StartDedicatedServer", "SetMapPic", "SetMapInfo", "ClearList" });
    lua_pushliteral(L, "");
    Answers(L, "CUIMapList", { "GetCommandLine" });
    lua_pushinteger(L, 0);
    Answers(L, "CUIMapList", { "GetCurGameType" });
    lua_pushboolean(L, true);
    Answers(L, "CUIMapList", { "IsEmpty" });
    Methods(L, "CUIMapInfo", { "Init", "InitMap" });

    const object init = globals(L)["CScriptXmlInit"];
    init["InitServerList"] = make_function(L, &InitWindow<ServerList>, false);
    init["InitMapList"] = make_function(L, &InitWindow<MapList>, false);
    init["InitMapInfo"] = make_function(L, &InitWindow<MapInfo>, false);
}

void RegisterMenu(lua_State* L)
{
    Methods(L, "CMainMenu", { "CancelDownload", "GetDemoInfo" });
    lua_pushboolean(L, true);
    Answers(L, "CMainMenu", { "ValidateCDKey" });
    lua_pushliteral(L, "");
    Answers(L, "CMainMenu", { "GetCDKey" });
    lua_pushliteral(L, "1.6.02");
    Answers(L, "CMainMenu", { "GetGSVer" });
    lua_pushstring(L, Core.UserName);
    Answers(L, "CMainMenu", { "GetPlayerName" });
    MenuAnswers(L, "GetPatchProgress", "Patch_Dawnload_Progress");
    MenuAnswers(L, "GetLoginMngr", "login_manager");
    MenuAnswers(L, "GetAccountMngr", "account_manager");
    MenuAnswers(L, "GetProfileStore", "profile_store");
}

struct RetiredNames
{
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIWindow, CMainMenu, CScriptXmlInit);
};

void RetiredNames::script_register(lua_State* L)
{
    RegisterGame(L);
    RegisterOnline(L);
    RegisterWindows(L);
    RegisterMenu(L);
}
} // namespace
