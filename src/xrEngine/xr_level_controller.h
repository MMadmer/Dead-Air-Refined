#pragma once

#include "xrCommon/xr_string.h"
#include "xrCommon/xr_map.h"

#include "xrCore/xrstring.h"

#include "xrEngine/xr_input.h" // Don't remove this include

#include "xrScriptEngine/ScriptExporter.hpp"

enum EGameActions : u32
{
    // Preserve the numeric IDs exposed by Dead Air to scripts, packets, and addons.
    kLEFT = 0,
    kRIGHT,
    kUP,
    kDOWN,
    kJUMP,
    kCROUCH,
    kACCEL,
    kSPRINT_TOGGLE,
    kFWD,
    kBACK,
    kL_STRAFE,
    kR_STRAFE,
    kL_LOOKOUT,
    kR_LOOKOUT,
    kCAM_1,
    kCAM_2,
    kCAM_3,
    kCAM_ZOOM_IN,
    kCAM_ZOOM_OUT,
    kTORCH,
    kNIGHT_VISION,
    kDETECTOR,
    kWPN_1,
    kWPN_2,
    kWPN_3,
    kWPN_4,
    kWPN_5,
    kWPN_6,
    kWPN_7,
    kARTEFACT,
    kWPN_NEXT,
    kWPN_FIRE,
    kWPN_ZOOM,
    kWPN_ZOOM_INC,
    kWPN_ZOOM_DEC,
    kWPN_RELOAD,
    kWPN_FUNC,
    kWPN_FIREMODE_PREV,
    kWPN_FIREMODE_NEXT,

    kPAUSE,
    kDROP,
    kUSE,
    kSCORES,
    kCHAT,
    kCHAT_TEAM,
    kSCREENSHOT,
    kQUIT,
    kCONSOLE,
    kINVENTORY,
    kBUY,
    kSKIN,
    kTEAM,
    kACTIVE_JOBS,
    kVOTE_BEGIN,
    kSHOW_ADMIN_MENU,
    kVOTE,
    kVOTEYES,
    kVOTENO,

    kNEXT_SLOT,
    kPREV_SLOT,

    kSPEECH_MENU_0,
    kSPEECH_MENU_1,
    kQUICK_USE_1,
    kQUICK_USE_2,
    kQUICK_USE_3,
    kQUICK_USE_4,

    kQUICK_SAVE,
    kQUICK_LOAD,
    kCUSTOM1,
    kCUSTOM2,
    kCUSTOM3,
    kCUSTOM4,
    kCUSTOM5,
    kCUSTOM6,
    kCUSTOM7,
    kCUSTOM8,
    kCUSTOM9,
    kCUSTOM10,
    kCUSTOM11,
    kCUSTOM12,
    kCUSTOM13,
    kCUSTOM14,
    kCUSTOM15,
    kCAM_AUTOAIM,
    kPDA_TAB1,
    kPDA_TAB2,
    kPDA_TAB3,
    kPDA_TAB4,
    kPDA_TAB5,
    kPDA_TAB6,

    // Engine-specific actions follow the complete legacy range.
    kLOOK_AROUND, // gamepad
    kMOVE_AROUND, // gamepad
    kCROUCH_TOGGLE,
    kENGINE,
    kCAM_4,
    kENTER,
    kMAP,
    kCONTACTS,
    kEXT_1,

    kSPEECH_MENU_2,
    kSPEECH_MENU_3,
    kSPEECH_MENU_4,
    kSPEECH_MENU_5,
    kSPEECH_MENU_6,
    kSPEECH_MENU_7,
    kSPEECH_MENU_8,
    kSPEECH_MENU_9,

    kUSE_BANDAGE,
    kUSE_MEDKIT,
    kALIFE_CMD,

    kKICK, // alpet: kick dynamic objects

    kEDITOR,

    // Contextual actions:
    // UI
    kUI_MOVE,
    kUI_MOVE_LEFT,
    kUI_MOVE_RIGHT,
    kUI_MOVE_UP,
    kUI_MOVE_DOWN,

    kUI_MOVE_SECONDARY,

    kUI_CLICK_1,
    kUI_CLICK_2,

    kUI_ACCEPT,
    kUI_BACK,
    kUI_ACTION_1,
    kUI_ACTION_2,

    kUI_TAB_PREV,
    kUI_TAB_NEXT,

    kUI_BUTTON_1,
    kUI_BUTTON_2,
    kUI_BUTTON_3,
    kUI_BUTTON_4,
    kUI_BUTTON_5,
    kUI_BUTTON_6,
    kUI_BUTTON_7,
    kUI_BUTTON_8,
    kUI_BUTTON_9,
    kUI_BUTTON_0,

    // PDA:
    kPDA_MAP_MOVE, // gamepad axis
    kPDA_MAP_MOVE_LEFT,
    kPDA_MAP_MOVE_RIGHT,
    kPDA_MAP_MOVE_UP,
    kPDA_MAP_MOVE_DOWN,

    kPDA_MAP_ZOOM_IN,
    kPDA_MAP_ZOOM_OUT,
    kPDA_MAP_ZOOM_RESET,

    kPDA_MAP_SHOW_ACTOR,
    kPDA_MAP_SHOW_LEGEND,

    kPDA_FILTER_TOGGLE,

    // Talk:
    kTALK_SWITCH_TO_TRADE, // _OR_UPGRADE
    kTALK_LOG_SCROLL,
    kTALK_LOG_SCROLL_UP,
    kTALK_LOG_SCROLL_DOWN,

    kWPN_8,
    // the debug menu (xrInterface/Views/Debug/UIDebugMenuWnd.h), after the numbered ones scripts and addons know
    kDEBUG_MENU,

    kWEAPON_WHEEL, // held: the wheel of weapons and devices; tapped: the weapon before this one

    // What a gamepad's buttons do while the player aims, over their other actions:
    kAIM_LEAN_LEFT,
    kAIM_LEAN_RIGHT,
    kAIM_ZOOM_IN,
    kAIM_ZOOM_OUT,
    kAIM_FIREMODE,
    kAIM_WPN_FUNC,
    kAIM_WPN_NEXT,

    // What they do while the player drives:
    kVEHICLE_THROTTLE,
    kVEHICLE_BRAKE,
    kVEHICLE_GEAR_UP,
    kVEHICLE_GEAR_DOWN,
    kVEHICLE_ENGINE,
    kVEHICLE_CAMERA, // the next view of the vehicle
    kVEHICLE_NEXT_SEAT, // over to the next empty seat of the vehicle

    kAUTO_WALK, // pressed: walks on by himself until pressed again or told to go somewhere
    kTELL_AROUND, // the narrator says how the player is and who and what is round him
    kPHOTO_MODE, // the world stands still and a free camera takes its pictures
    kLASTACTION,
    kNOTBINDED
};

static_assert(kWPN_7 == 28);
static_assert(kARTEFACT == 29);
static_assert(kPDA_TAB6 == 89);

enum class EKeyContext
{
    Undefined = 0, // default behaviour
    UI, // UI overall
    PDA,
    Talk,
    Aim, // a gamepad's while the player looks down the sights
    Vehicle, // while the player sits in a seat; most of it is a gamepad's, for the driver
    Count
};

// What an action takes from its key: how far it is pressed, or where a stick points.
enum class EActionKind : u8
{
    Button,
    Stick,
};

struct keyboard_key
{
    pcstr key_name;
    int dik;
    pcstr english_name; // where neither the layout of the keyboard nor the texts name it
};

struct game_action
{
    pcstr action_name;
    EGameActions id;
    EKeyContext key_context{ EKeyContext::Undefined };
    // of the network game: the name and the id stay for scripts and settings files, no key runs it
    bool retired{};
    EActionKind kind{ EActionKind::Button };
};

#define bindtypes_count 3
struct key_binding
{
    game_action* m_action;
    keyboard_key* m_keyboard[bindtypes_count];
};

extern game_action actions[];
extern keyboard_key keyboards[];

bool CanShareKey(const game_action& a, const game_action& b);

EGameActions ActionNameToId(pcstr name, bool silent = false);
game_action* ActionNameToPtr(pcstr name, bool silent = false);

pcstr DikToKeyname(int dik);
int KeynameToDik(pcstr name, bool silent = false);
keyboard_key* KeynameToPtr(pcstr name, bool silent = false);
keyboard_key* DikToPtr(int dik, bool silent);
// What the player knows the key by: made of the layout of his keyboard, the gamepad in use and the texts as they are now.
pcstr KeyLocalName(const keyboard_key& key);

bool IsBinded(EGameActions action_id, int dik, EKeyContext context = EKeyContext::Undefined);
int GetActionDik(EGameActions action_id, int idx = -1);
// How many times the bindings were changed.
u32 BindingsStamp();
// The key of one of the action's bindings: the first, the second or the gamepad's.
keyboard_key* GetActionKey(EGameActions action_id, int idx);
// The one it has after default_controls.
keyboard_key* GetDefaultActionKey(EGameActions action_id, int idx);
EGameActions GetBindedAction(int dik, EKeyContext context = EKeyContext::Undefined);

pcstr GetActionBinding(EGameActions action);

// The game's action behind one of a gamepad's contexts, any other as it is.
EGameActions PlainAction(EGameActions action);

template <typename Invocable>
void ForAllActionKeys(EGameActions action_id, Invocable&& invocable)
{
    for (size_t i = 0; i < bindtypes_count; ++i)
    {
        const int key = GetActionDik(action_id, i);
        if (key == SDL_SCANCODE_UNKNOWN)
            continue;

        if constexpr (std::is_invocable_r_v<bool, Invocable, size_t, int>)
        {
            if (invocable(i, key))
                break;
        }
        else
        {
            static_assert(std::is_invocable_v<Invocable, size_t, int>);
            invocable(i, key);
        }
    }
}

extern void CCC_RegisterInput();
extern void CCC_DeregisterInput();

struct con_cmd
{
    shared_str cmd;
};

class ConsoleBindCmds
{
public:
    xr_map<int, con_cmd> m_bindConsoleCmds;

    void bind(int dik, LPCSTR N);
    void unbind(int dik);
    bool execute(int dik);
    void clear();
    void save(IWriter* F);
};

extern ConsoleBindCmds g_consoleBindCmds;

struct key_binding_registrator
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};
