#include "stdafx.h"

#include "xr_level_controller.h"
#include "ActionMap.h"
#include "AddedActions.h"
#include "KeptBindings.h"
#include "xr_input.h"

#include "xrLocalization/StringTable.h"
#include "xrLocalization/TextMarks.h"

#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"

constexpr size_t bindings_count = kLASTACTION + AddedActions::Most;

static key_binding g_key_bindings[bindings_count];
static ActionMap g_action_map; // of the bindings above: whoever changes one builds it again
static u32 g_bindings_stamp;
static KeptBindings g_kept_bindings;

// The bindings of the game's actions lie by their numbers, those of the modules' after them; the rest is room for more.
static size_t BindingsInUse() { return kLASTACTION + AddedActions::Count(); }

// bindings_count: there is no such action.
static size_t IndexOf(EGameActions action)
{
    if (action < kLASTACTION)
        return action;
    const size_t added = static_cast<size_t>(action) - AddedActions::FirstId;
    return added < AddedActions::Count() ? kLASTACTION + added : bindings_count;
}

static void BindingsChanged()
{
    g_action_map.Build({g_key_bindings, BindingsInUse()});
    ++g_bindings_stamp;
}

// The texts name actions, and they are read before the bindings are.
static const struct TextsKnowActions
{
    TextsKnowActions()
    {
        Localization::know_actions([](const pcstr name) -> std::optional<u32>
        {
            const game_action* const action = ActionNameToPtr(name);
            return action ? std::optional(u32(action->id)) : std::nullopt;
        });
    }
} g_texts_know_actions;

u32 BindingsStamp() { return g_bindings_stamp; }

static u32 g_layout_stamp; // how many times the layout of the keyboard or the gamepad in use was another
static BOOL g_remapped = false; // the layout is watched: a key was bound

// What a name that is shown was made of: it is made again when one of these is another.
struct NameSources
{
    u32 texts{}, layout{}, bindings{};
    bool operator==(const NameSources&) const = default;
};

struct action_binding_desc
{
    NameSources made_of;
    string128 keyboard_mouse;
    string128 controller;
};

static action_binding_desc g_action_bindings[bindings_count];

// clang-format off
game_action actions[] =
{
    { "left",                   kLEFT },
    { "right",                  kRIGHT },
    { "up",                     kUP },
    { "down",                   kDOWN },

    { "jump",                   kJUMP },
    { "crouch",                 kCROUCH },
    { "accel",                  kACCEL },
    { "sprint_toggle",          kSPRINT_TOGGLE },

    { "forward",                kFWD },
    { "back",                   kBACK },
    { "lstrafe",                kL_STRAFE },
    { "rstrafe",                kR_STRAFE },

    { "llookout",               kL_LOOKOUT },
    { "rlookout",               kR_LOOKOUT },

    { "cam_1",                  kCAM_1 },
    { "cam_2",                  kCAM_2 },
    { "cam_3",                  kCAM_3 },
    { "cam_zoom_in",            kCAM_ZOOM_IN },
    { "cam_zoom_out",           kCAM_ZOOM_OUT },

    { "torch",                  kTORCH },
    { "night_vision",           kNIGHT_VISION },
    { "show_detector",          kDETECTOR },

    { "wpn_1",                  kWPN_1 },
    { "wpn_2",                  kWPN_2 },
    { "wpn_3",                  kWPN_3 },
    { "wpn_4",                  kWPN_4 },
    { "wpn_5",                  kWPN_5 },
    { "wpn_6",                  kWPN_6 },
    { "wpn_7",                  kWPN_7 },
    { "artefact",               kARTEFACT },
    { "wpn_next",               kWPN_NEXT }, // means next ammo type
    { "wpn_fire",               kWPN_FIRE },
    { "wpn_zoom",               kWPN_ZOOM },
    { "wpn_zoom_inc",           kWPN_ZOOM_INC },
    { "wpn_zoom_dec",           kWPN_ZOOM_DEC },
    { "wpn_reload",             kWPN_RELOAD },
    { "wpn_func",               kWPN_FUNC },
    { "wpn_firemode_prev",      kWPN_FIREMODE_PREV },
    { "wpn_firemode_next",      kWPN_FIREMODE_NEXT },

    { "pause",                  kPAUSE },
    { "drop",                   kDROP },
    { "use",                    kUSE },
    { "scores",                 kSCORES },
    { "chat",                   kCHAT,                      EKeyContext::Undefined, true },
    { "chat_team",              kCHAT_TEAM,                 EKeyContext::Undefined, true },
    { "screenshot",             kSCREENSHOT },
    { "quit",                   kQUIT },
    { "console",                kCONSOLE },
    { "inventory",              kINVENTORY },
    { "buy_menu",               kBUY,                       EKeyContext::Undefined, true },
    { "skin_menu",              kSKIN,                      EKeyContext::Undefined, true },
    { "team_menu",              kTEAM,                      EKeyContext::Undefined, true },
    { "active_jobs",            kACTIVE_JOBS },

    { "vote_begin",             kVOTE_BEGIN,                EKeyContext::Undefined, true },
    { "show_admin_menu",        kSHOW_ADMIN_MENU,           EKeyContext::Undefined, true },
    { "vote",                   kVOTE,                      EKeyContext::Undefined, true },
    { "vote_yes",               kVOTEYES,                   EKeyContext::Undefined, true },
    { "vote_no",                kVOTENO,                    EKeyContext::Undefined, true },

    { "next_slot",              kNEXT_SLOT },
    { "prev_slot",              kPREV_SLOT },

    { "speech_menu_0",          kSPEECH_MENU_0,             EKeyContext::Undefined, true },
    { "speech_menu_1",          kSPEECH_MENU_1,             EKeyContext::Undefined, true },

    { "quick_use_1",            kQUICK_USE_1 },
    { "quick_use_2",            kQUICK_USE_2 },
    { "quick_use_3",            kQUICK_USE_3 },
    { "quick_use_4",            kQUICK_USE_4 },

    { "quick_save",             kQUICK_SAVE },
    { "quick_load",             kQUICK_LOAD },

    { "custom1",                kCUSTOM1 },
    { "custom2",                kCUSTOM2 },
    { "custom3",                kCUSTOM3 },
    { "custom4",                kCUSTOM4 },
    { "custom5",                kCUSTOM5 },
    { "custom6",                kCUSTOM6 },
    { "custom7",                kCUSTOM7 },
    { "custom8",                kCUSTOM8 },
    { "custom9",                kCUSTOM9 },
    { "custom10",               kCUSTOM10 },
    { "custom11",               kCUSTOM11 },
    { "custom12",               kCUSTOM12 },
    { "custom13",               kCUSTOM13 },
    { "custom14",               kCUSTOM14 },
    { "custom15",               kCUSTOM15 },

    { "cam_autoaim",            kCAM_AUTOAIM },

    { "pda_tab1",               kPDA_TAB1 },
    { "pda_tab2",               kPDA_TAB2 },
    { "pda_tab3",               kPDA_TAB3 },
    { "pda_tab4",               kPDA_TAB4 },
    { "pda_tab5",               kPDA_TAB5 },
    { "pda_tab6",               kPDA_TAB6 },

    { "look_around",            kLOOK_AROUND, EKeyContext::Undefined, false, EActionKind::Stick }, // gamepad
    { "move_around",            kMOVE_AROUND, EKeyContext::Undefined, false, EActionKind::Stick }, // gamepad
    { "crouch_toggle",          kCROUCH_TOGGLE },
    { "turn_engine",            kENGINE },
    { "cam_4",                  kCAM_4 },
    { "enter",                  kENTER },
    { "map",                    kMAP },
    { "contacts",               kCONTACTS },
    { "ext_1",                  kEXT_1 },

    { "speech_menu_2",          kSPEECH_MENU_2,             EKeyContext::Undefined, true },
    { "speech_menu_3",          kSPEECH_MENU_3,             EKeyContext::Undefined, true },
    { "speech_menu_4",          kSPEECH_MENU_4,             EKeyContext::Undefined, true },
    { "speech_menu_5",          kSPEECH_MENU_5,             EKeyContext::Undefined, true },
    { "speech_menu_6",          kSPEECH_MENU_6,             EKeyContext::Undefined, true },
    { "speech_menu_7",          kSPEECH_MENU_7,             EKeyContext::Undefined, true },
    { "speech_menu_8",          kSPEECH_MENU_8,             EKeyContext::Undefined, true },
    { "speech_menu_9",          kSPEECH_MENU_9,             EKeyContext::Undefined, true },

    { "use_bandage",            kUSE_BANDAGE },
    { "use_medkit",             kUSE_MEDKIT },
    { "alife_command",          kALIFE_CMD },

    { "kick",                   kKICK },

    { "editor",                 kEDITOR },

    // Contextual actions:
    // UI
    { "ui_move",                kUI_MOVE, EKeyContext::UI, false, EActionKind::Stick },
    { "ui_move_left",           kUI_MOVE_LEFT, EKeyContext::UI },
    { "ui_move_right",          kUI_MOVE_RIGHT, EKeyContext::UI },
    { "ui_move_up",             kUI_MOVE_UP, EKeyContext::UI },
    { "ui_move_down",           kUI_MOVE_DOWN, EKeyContext::UI },

    { "ui_move_secondary",      kUI_MOVE_SECONDARY, EKeyContext::UI, false, EActionKind::Stick },

    { "ui_click_1",             kUI_CLICK_1, EKeyContext::UI },
    { "ui_click_2",             kUI_CLICK_2, EKeyContext::UI },

    { "ui_accept",              kUI_ACCEPT, EKeyContext::UI },
    { "ui_back",                kUI_BACK, EKeyContext::UI },
    { "ui_action_1",            kUI_ACTION_1, EKeyContext::UI },
    { "ui_action_2",            kUI_ACTION_2, EKeyContext::UI },

    { "ui_tab_prev",            kUI_TAB_PREV, EKeyContext::UI },
    { "ui_tab_next",            kUI_TAB_NEXT, EKeyContext::UI },

    { "ui_button_1",            kUI_BUTTON_1, EKeyContext::UI },
    { "ui_button_2",            kUI_BUTTON_2, EKeyContext::UI },
    { "ui_button_3",            kUI_BUTTON_3, EKeyContext::UI },
    { "ui_button_4",            kUI_BUTTON_4, EKeyContext::UI },
    { "ui_button_5",            kUI_BUTTON_5, EKeyContext::UI },
    { "ui_button_6",            kUI_BUTTON_6, EKeyContext::UI },
    { "ui_button_7",            kUI_BUTTON_7, EKeyContext::UI },
    { "ui_button_8",            kUI_BUTTON_8, EKeyContext::UI },
    { "ui_button_9",            kUI_BUTTON_9, EKeyContext::UI },
    { "ui_button_0",            kUI_BUTTON_0, EKeyContext::UI },

    // PDA:
    { "pda_map_move",           kPDA_MAP_MOVE, EKeyContext::PDA, false, EActionKind::Stick },
    { "pda_map_move_left",      kPDA_MAP_MOVE_LEFT, EKeyContext::PDA },
    { "pda_map_move_right",     kPDA_MAP_MOVE_RIGHT, EKeyContext::PDA },
    { "pda_map_move_up",        kPDA_MAP_MOVE_UP, EKeyContext::PDA },
    { "pda_map_move_down",      kPDA_MAP_MOVE_DOWN, EKeyContext::PDA },

    { "pda_map_zoom_in",        kPDA_MAP_ZOOM_IN, EKeyContext::PDA },
    { "pda_map_zoom_out",       kPDA_MAP_ZOOM_OUT, EKeyContext::PDA },
    { "pda_map_zoom_reset",     kPDA_MAP_ZOOM_RESET, EKeyContext::PDA },

    { "pda_map_show_actor",     kPDA_MAP_SHOW_ACTOR, EKeyContext::PDA },
    { "pda_map_show_legend",    kPDA_MAP_SHOW_LEGEND, EKeyContext::PDA },

    { "pda_filter_toggle",      kPDA_FILTER_TOGGLE, EKeyContext::PDA },

    // Talk:
    { "talk_switch_to_trade",   kTALK_SWITCH_TO_TRADE, EKeyContext::Talk },
    { "talk_log_scroll",        kTALK_LOG_SCROLL, EKeyContext::Talk, false, EActionKind::Stick },
    { "talk_log_scroll_up",     kTALK_LOG_SCROLL_UP, EKeyContext::Talk },
    { "talk_log_scroll_down",   kTALK_LOG_SCROLL_DOWN, EKeyContext::Talk },

    { "wpn_8",                  kWPN_8 },
    { "debug_menu",             kDEBUG_MENU },

    { "weapon_wheel",           kWEAPON_WHEEL },

    { "aim_lean_left",          kAIM_LEAN_LEFT, EKeyContext::Aim },
    { "aim_lean_right",         kAIM_LEAN_RIGHT, EKeyContext::Aim },
    { "aim_zoom_in",            kAIM_ZOOM_IN, EKeyContext::Aim },
    { "aim_zoom_out",           kAIM_ZOOM_OUT, EKeyContext::Aim },
    { "aim_firemode",           kAIM_FIREMODE, EKeyContext::Aim },
    { "aim_wpn_func",           kAIM_WPN_FUNC, EKeyContext::Aim },
    { "aim_wpn_next",           kAIM_WPN_NEXT, EKeyContext::Aim },

    // Driving:
    { "vehicle_throttle",       kVEHICLE_THROTTLE, EKeyContext::Vehicle },
    { "vehicle_brake",          kVEHICLE_BRAKE, EKeyContext::Vehicle },
    { "vehicle_gear_up",        kVEHICLE_GEAR_UP, EKeyContext::Vehicle },
    { "vehicle_gear_down",      kVEHICLE_GEAR_DOWN, EKeyContext::Vehicle },
    { "vehicle_engine",         kVEHICLE_ENGINE, EKeyContext::Vehicle },
    { "vehicle_camera",         kVEHICLE_CAMERA, EKeyContext::Vehicle },
    { "vehicle_next_seat",      kVEHICLE_NEXT_SEAT, EKeyContext::Vehicle },

    { "auto_walk",              kAUTO_WALK },
    { "tell_around",            kTELL_AROUND },
    { "photo_mode",             kPHOTO_MODE },

    { nullptr,                  kLASTACTION }
};

keyboard_key keyboards[] =
{
    { "kA",                     SDL_SCANCODE_A,                  "A" },
    { "kB",                     SDL_SCANCODE_B,                  "B" },
    { "kC",                     SDL_SCANCODE_C,                  "C" },
    { "kD",                     SDL_SCANCODE_D,                  "D" },
    { "kE",                     SDL_SCANCODE_E,                  "E" },
    { "kF",                     SDL_SCANCODE_F,                  "F" },
    { "kG",                     SDL_SCANCODE_G,                  "G" },
    { "kH",                     SDL_SCANCODE_H,                  "H" },
    { "kI",                     SDL_SCANCODE_I,                  "I" },
    { "kJ",                     SDL_SCANCODE_J,                  "J" },
    { "kK",                     SDL_SCANCODE_K,                  "K" },
    { "kL",                     SDL_SCANCODE_L,                  "L" },
    { "kM",                     SDL_SCANCODE_M,                  "M" },
    { "kN",                     SDL_SCANCODE_N,                  "N" },
    { "kO",                     SDL_SCANCODE_O,                  "O" },
    { "kP",                     SDL_SCANCODE_P,                  "P" },
    { "kQ",                     SDL_SCANCODE_Q,                  "Q" },
    { "kR",                     SDL_SCANCODE_R,                  "R" },
    { "kS",                     SDL_SCANCODE_S,                  "S" },
    { "kT",                     SDL_SCANCODE_T,                  "T" },
    { "kU",                     SDL_SCANCODE_U,                  "U" },
    { "kV",                     SDL_SCANCODE_V,                  "V" },
    { "kW",                     SDL_SCANCODE_W,                  "W" },
    { "kX",                     SDL_SCANCODE_X,                  "X" },
    { "kY",                     SDL_SCANCODE_Y,                  "Y" },
    { "kZ",                     SDL_SCANCODE_Z,                  "Z" },

    { "k1",                     SDL_SCANCODE_1,                  "1" },
    { "k2",                     SDL_SCANCODE_2,                  "2" },
    { "k3",                     SDL_SCANCODE_3,                  "3" },
    { "k4",                     SDL_SCANCODE_4,                  "4" },
    { "k5",                     SDL_SCANCODE_5,                  "5" },
    { "k6",                     SDL_SCANCODE_6,                  "6" },
    { "k7",                     SDL_SCANCODE_7,                  "7" },
    { "k8",                     SDL_SCANCODE_8,                  "8" },
    { "k9",                     SDL_SCANCODE_9,                  "9" },
    { "k0",                     SDL_SCANCODE_0,                  "0" },

    { "kRETURN",                SDL_SCANCODE_RETURN,             "Return" },
    { "kESCAPE",                SDL_SCANCODE_ESCAPE,             "Escape" },
    { "kBACK",                  SDL_SCANCODE_BACKSPACE,          "Backspace" },
    { "kTAB",                   SDL_SCANCODE_TAB,                "Tab" },
    { "kSPACE",                 SDL_SCANCODE_SPACE,              "Space" },

    { "kMINUS",                 SDL_SCANCODE_MINUS,              "Minus" },
    { "kEQUALS",                SDL_SCANCODE_EQUALS,             "Equals" },
    { "kLBRACKET",              SDL_SCANCODE_LEFTBRACKET,        "Left bracket" },
    { "kRBRACKET",              SDL_SCANCODE_RIGHTBRACKET,       "Right bracket" },
    { "kBACKSLASH",             SDL_SCANCODE_BACKSLASH,          "Backslash" },
    { "kNONUSHASH",             SDL_SCANCODE_NONUSHASH,          "Non US Hash" },

    { "kSEMICOLON",             SDL_SCANCODE_SEMICOLON,          "Semicolon" },
    { "kAPOSTROPHE",            SDL_SCANCODE_APOSTROPHE,         "Apostrophe" },
    { "kGRAVE",                 SDL_SCANCODE_GRAVE,              "Grave" },
    { "kCOMMA",                 SDL_SCANCODE_COMMA,              "Comma" },
    { "kPERIOD",                SDL_SCANCODE_PERIOD,             "Period" },
    { "kSLASH",                 SDL_SCANCODE_SLASH,              "Slash" },

    { "kCAPITAL",               SDL_SCANCODE_CAPSLOCK,           "Caps Lock" },

    { "kF1",                    SDL_SCANCODE_F1,                 "F1" },
    { "kF2",                    SDL_SCANCODE_F2,                 "F2" },
    { "kF3",                    SDL_SCANCODE_F3,                 "F3" },
    { "kF4",                    SDL_SCANCODE_F4,                 "F4" },
    { "kF5",                    SDL_SCANCODE_F5,                 "F5" },
    { "kF6",                    SDL_SCANCODE_F6,                 "F6" },
    { "kF7",                    SDL_SCANCODE_F7,                 "F7" },
    { "kF8",                    SDL_SCANCODE_F8,                 "F8" },
    { "kF9",                    SDL_SCANCODE_F9,                 "F9" },
    { "kF10",                   SDL_SCANCODE_F10,                "F10" },
    { "kF11",                   SDL_SCANCODE_F11,                "F11" },
    { "kF12",                   SDL_SCANCODE_F12,                "F12" },

    { "kPRINTSCREEN",           SDL_SCANCODE_PRINTSCREEN,        "Print Screen" },
    { "kSCROLL",                SDL_SCANCODE_SCROLLLOCK,         "Scroll Lock" },
    { "kPAUSE",                 SDL_SCANCODE_PAUSE,              "Pause" },
    { "kINSERT",                SDL_SCANCODE_INSERT,             "Insert" },

    { "kHOME",                  SDL_SCANCODE_HOME,               "Home" },
    { "kPGUP",                  SDL_SCANCODE_PAGEUP,             "Page Up" },
    { "kDELETE",                SDL_SCANCODE_DELETE,             "Delete" },
    { "kEND",                   SDL_SCANCODE_END,                "End" },
    { "kPGDN",                  SDL_SCANCODE_PAGEDOWN,           "Page Down" },

    { "kRIGHT",                 SDL_SCANCODE_RIGHT,              "Right" },
    { "kLEFT",                  SDL_SCANCODE_LEFT,               "Left" },
    { "kDOWN",                  SDL_SCANCODE_DOWN,               "Down" },
    { "kUP",                    SDL_SCANCODE_UP,                 "Up" },

    { "kNUMLOCK",               SDL_SCANCODE_NUMLOCKCLEAR,       "Num Lock" },

    { "kDIVIDE",                SDL_SCANCODE_KP_DIVIDE,          "Numpad Divide" },
    { "kMULTIPLY",              SDL_SCANCODE_KP_MULTIPLY,        "Numpad Multiply" },
    { "kSUBTRACT",              SDL_SCANCODE_KP_MINUS,           "Numpad Minus" },
    { "kADD",                   SDL_SCANCODE_KP_PLUS,            "Numpad Plus" },
    { "kNUMPADENTER",           SDL_SCANCODE_KP_ENTER,           "Numpad Enter" },

    { "kNUMPAD1",               SDL_SCANCODE_KP_1,               "Numpad 1" },
    { "kNUMPAD2",               SDL_SCANCODE_KP_2,               "Numpad 2" },
    { "kNUMPAD3",               SDL_SCANCODE_KP_3,               "Numpad 3" },
    { "kNUMPAD4",               SDL_SCANCODE_KP_4,               "Numpad 4" },
    { "kNUMPAD5",               SDL_SCANCODE_KP_5,               "Numpad 5" },
    { "kNUMPAD6",               SDL_SCANCODE_KP_6,               "Numpad 6" },
    { "kNUMPAD7",               SDL_SCANCODE_KP_7,               "Numpad 7" },
    { "kNUMPAD8",               SDL_SCANCODE_KP_8,               "Numpad 8" },
    { "kNUMPAD9",               SDL_SCANCODE_KP_9,               "Numpad 9" },
    { "kNUMPAD0",               SDL_SCANCODE_KP_0,               "Numpad 0" },

    { "kNUMPADPERIOD",          SDL_SCANCODE_KP_PERIOD,          "Numpad Period" },
    { "kNONUSBACKSLASH",        SDL_SCANCODE_NONUSBACKSLASH,     "Non US Backslash" },
    { "kAPPLICATION",           SDL_SCANCODE_APPLICATION,        "Application" },
    { "kPOWER",                 SDL_SCANCODE_POWER,              "Power" },
    { "kNUMPADEQUALS",          SDL_SCANCODE_KP_EQUALS,          "Numpad Equals" },

    { "kF13",                   SDL_SCANCODE_F13,                "F13" },
    { "kF14",                   SDL_SCANCODE_F14,                "F14" },
    { "kF15",                   SDL_SCANCODE_F15,                "F15" },
    { "kF16",                   SDL_SCANCODE_F16,                "F16" },
    { "kF17",                   SDL_SCANCODE_F17,                "F17" },
    { "kF18",                   SDL_SCANCODE_F18,                "F18" },
    { "kF19",                   SDL_SCANCODE_F19,                "F19" },
    { "kF20",                   SDL_SCANCODE_F20,                "F20" },
    { "kF21",                   SDL_SCANCODE_F21,                "F21" },
    { "kF22",                   SDL_SCANCODE_F22,                "F22" },
    { "kF23",                   SDL_SCANCODE_F23,                "F23" },
    { "kF24",                   SDL_SCANCODE_F24,                "F24" },

    { "kEXECUTE",               SDL_SCANCODE_EXECUTE,            "Execute" },
    { "kHELP",                  SDL_SCANCODE_HELP,               "Help" },
    { "kMENU",                  SDL_SCANCODE_MENU,               "Menu" },

    { "kSELECT",                SDL_SCANCODE_SELECT,             "Select" },
    { "kSTOP",                  SDL_SCANCODE_STOP,               "Stop" },

    { "kREDO",                  SDL_SCANCODE_AGAIN,              "Redo" },
    { "kUNDO",                  SDL_SCANCODE_UNDO,               "Undo" },

    { "kCUT",                   SDL_SCANCODE_CUT,                "Cut" },
    { "kCOPY",                  SDL_SCANCODE_COPY,               "Copy" },
    { "kPASTE",                 SDL_SCANCODE_PASTE,              "Paste" },

    { "kFIND",                  SDL_SCANCODE_FIND,               "Find" },

    { "kMUTE",                  SDL_SCANCODE_MUTE,               "Mute" },
    { "kVOLUMEUP",              SDL_SCANCODE_VOLUMEUP,           "Volume Up" },
    { "kVOLUMEDOWN",            SDL_SCANCODE_VOLUMEDOWN,         "Volume Down" },

    { "kNUMPADCOMMA",           SDL_SCANCODE_KP_COMMA,           "Numpad Comma" },
    { "kNUMPADEQUALSAS400",     SDL_SCANCODE_KP_EQUALSAS400,     "Equals AS400" },

    { "kINTERNATIONAL1",        SDL_SCANCODE_INTERNATIONAL1,     "kINTERNATIONAL1" /* Give a better name? */ },
    { "kINTERNATIONAL2",        SDL_SCANCODE_INTERNATIONAL2,     "kINTERNATIONAL2" /* Give a better name? */ },
    { "kYEN",                   SDL_SCANCODE_INTERNATIONAL3,     "Yen" },
    { "kINTERNATIONAL4",        SDL_SCANCODE_INTERNATIONAL4,     "kINTERNATIONAL4" /* Give a better name? */ },
    { "kINTERNATIONAL5",        SDL_SCANCODE_INTERNATIONAL5,     "kINTERNATIONAL5" /* Give a better name? */ },
    { "kINTERNATIONAL6",        SDL_SCANCODE_INTERNATIONAL6,     "kINTERNATIONAL6" /* Give a better name? */ },
    { "kINTERNATIONAL7",        SDL_SCANCODE_INTERNATIONAL7,     "kINTERNATIONAL7" /* Give a better name? */ },
    { "kINTERNATIONAL8",        SDL_SCANCODE_INTERNATIONAL8,     "kINTERNATIONAL8" /* Give a better name? */ },
    { "kINTERNATIONAL9",        SDL_SCANCODE_INTERNATIONAL9,     "kINTERNATIONAL9" /* Give a better name? */ },

    { "kHANGUL",                SDL_SCANCODE_LANG1,              "Hangul" },
    { "kHANJA",                 SDL_SCANCODE_LANG2,              "Hanja" },
    { "kKATAKANA",              SDL_SCANCODE_LANG3,              "Katakana" },
    { "kHIRAGANA",              SDL_SCANCODE_LANG4,              "Hiragana" },
    { "kZENHANKAKU",            SDL_SCANCODE_LANG5,              "Zen-Han-kaku" },
    { "kLANG6",                 SDL_SCANCODE_LANG6,              "kLANG6" /* Give a better name? */ },
    { "kLANG7",                 SDL_SCANCODE_LANG7,              "kLANG7" /* Give a better name? */ },
    { "kLANG8",                 SDL_SCANCODE_LANG8,              "kLANG8" /* Give a better name? */ },
    { "kLANG9",                 SDL_SCANCODE_LANG9,              "kLANG9" /* Give a better name? */ },

    { "kALTERASE",              SDL_SCANCODE_ALTERASE,           "Alterase" },
    { "kCANCEL",                SDL_SCANCODE_CANCEL,             "Cancel" },
    { "kCLEAR",                 SDL_SCANCODE_CLEAR,              "Clear" },
    { "kPRIOR",                 SDL_SCANCODE_PRIOR,              "Prior" },
    { "kRETURN2",               SDL_SCANCODE_RETURN2,            "Return 2" },
    { "kSEPARATOR",             SDL_SCANCODE_SEPARATOR,          "Separator" },
    { "kOUT",                   SDL_SCANCODE_OUT,                "Out" },
    { "kOPER",                  SDL_SCANCODE_OPER,               "Oper" },
    { "kCLEARAGAIN",            SDL_SCANCODE_CLEARAGAIN,         "Clear Again" },
    { "kCRSEL",                 SDL_SCANCODE_CRSEL,              "Crsel" },
    { "kEXSEL",                 SDL_SCANCODE_EXSEL,              "Excel" },

    { "kNUMPAD_00",             SDL_SCANCODE_KP_00,              "Numpad 00" },
    { "kNUMPAD_000",            SDL_SCANCODE_KP_000,             "Numpad 000" },
    { "kTHOUSANDSSEPARATOR",    SDL_SCANCODE_THOUSANDSSEPARATOR, "Thousand Separator" },
    { "kDECIMALSEPARATOR",      SDL_SCANCODE_DECIMALSEPARATOR,   "Decimal Separator" },
    { "kCURRENCYUNIT",          SDL_SCANCODE_CURRENCYUNIT,       "Currency Unit" },
    { "kCURRENCYSUBUNIT",       SDL_SCANCODE_CURRENCYSUBUNIT,    "Currency Subunit" },

    { "kNUMPAD_LEFTPAREN",      SDL_SCANCODE_KP_LEFTPAREN,       "Numpad Left Paren" },
    { "kNUMPAD_RIGHTPAREN",     SDL_SCANCODE_KP_RIGHTPAREN,      "Numpad Right Paren" },
    { "kNUMPAD_LEFTBRACE",      SDL_SCANCODE_KP_LEFTBRACE,       "Numpad Left Brace" },
    { "kNUMPAD_RIGHTBRACE",     SDL_SCANCODE_KP_RIGHTBRACE,      "Numpad Right Brace" },
    { "kNUMPAD_TAB",            SDL_SCANCODE_KP_TAB,             "Numpad Tab" },
    { "kNUMPAD_BACKSPACE",      SDL_SCANCODE_KP_BACKSPACE,       "Numpad Backspace" },

    { "kNUMPAD_A",              SDL_SCANCODE_KP_A,               "Numpad A" },
    { "kNUMPAD_B",              SDL_SCANCODE_KP_B,               "Numpad B" },
    { "kNUMPAD_C",              SDL_SCANCODE_KP_C,               "Numpad C" },
    { "kNUMPAD_D",              SDL_SCANCODE_KP_D,               "Numpad D" },
    { "kNUMPAD_E",              SDL_SCANCODE_KP_E,               "Numpad E" },
    { "kNUMPAD_F",              SDL_SCANCODE_KP_F,               "Numpad F" },

    { "kNUMPAD_XOR",            SDL_SCANCODE_KP_XOR,             "Numpad XOR" },

    { "kNUMPAD_POWER",          SDL_SCANCODE_KP_POWER,           "Numpad Power" },
    { "kNUMPAD_PERCENT",        SDL_SCANCODE_KP_PERCENT,         "Numpad Percent" },

    { "kNUMPAD_LESS",           SDL_SCANCODE_KP_LESS,            "Numpad Less" },
    { "kNUMPAD_GREATER",        SDL_SCANCODE_KP_GREATER,         "Numpad Greater" },

    { "kNUMPAD_AMPERSAND",      SDL_SCANCODE_KP_AMPERSAND,       "Numpad Ampersand" },
    { "kNUMPAD_DBLAMPERSAND",   SDL_SCANCODE_KP_DBLAMPERSAND,    "Numpad Double Ampersand" },

    { "kNUMPAD_VERTICALBAR",    SDL_SCANCODE_KP_VERTICALBAR,     "Numpad Vertical Bar" },
    { "kNUMPAD_DBLVERTICALBAR", SDL_SCANCODE_KP_DBLVERTICALBAR,  "Numpad Double Vertical Bar" },

    { "kNUMPAD_COLON",          SDL_SCANCODE_KP_COLON,           "Numpad Colon" },
    { "kNUMPAD_HASH",           SDL_SCANCODE_KP_HASH,            "Numpad Hash" },
    { "kNUMPAD_SPACE",          SDL_SCANCODE_KP_SPACE,           "Numpad Space" },
    { "kNUMPAD_AT",             SDL_SCANCODE_KP_AT,              "Numpad At" },
    { "kNUMPAD_EXCLAM",         SDL_SCANCODE_KP_EXCLAM,          "Numpad Exclam" },

    { "kNUMPAD_MEMSTORE",       SDL_SCANCODE_KP_MEMSTORE,        "Numpad Mem Store" },
    { "kNUMPAD_MEMRECALL",      SDL_SCANCODE_KP_MEMRECALL,       "Numpad Mem Recall" },
    { "kNUMPAD_MEMCLEAR",       SDL_SCANCODE_KP_MEMCLEAR,        "Numpad Mem Clear" },
    { "kNUMPAD_MEMADD",         SDL_SCANCODE_KP_MEMADD,          "Numpad Mem Add" },
    { "kNUMPAD_MEMSUBTRACT",    SDL_SCANCODE_KP_MEMSUBTRACT,     "Numpad Mem Subtract" },
    { "kNUMPAD_MEMMULTIPLY",    SDL_SCANCODE_KP_MEMMULTIPLY,     "Numpad Mem Multiply" },
    { "kNUMPAD_MEMDIVIDE",      SDL_SCANCODE_KP_MEMDIVIDE,       "Numpad Mem Divide" },

    { "kNUMPAD_PLUSMINUS",      SDL_SCANCODE_KP_PLUSMINUS,       "Numpad Plus-Minus" },
    { "kNUMPAD_CLEAR",          SDL_SCANCODE_KP_CLEAR,           "Numpad Clear" },
    { "kNUMPAD_CLEARENTRY",     SDL_SCANCODE_KP_CLEARENTRY,      "Numpad Clear Entry" },
    { "kNUMPAD_BINARY",         SDL_SCANCODE_KP_BINARY,          "Numpad Binary" },
    { "kNUMPAD_OCTAL",          SDL_SCANCODE_KP_OCTAL,           "Numpad Octal" },
    { "kNUMPAD_DECIMAL",        SDL_SCANCODE_KP_DECIMAL,         "Numpad Decimal" },
    { "kNUMPAD_HEXADECIMAL",    SDL_SCANCODE_KP_HEXADECIMAL,     "Numpad Hexadecimal" },

    { "kLCONTROL",              SDL_SCANCODE_LCTRL,              "Left Ctrl" },
    { "kLSHIFT",                SDL_SCANCODE_LSHIFT,             "Left shift" },
    { "kLMENU",                 SDL_SCANCODE_LALT,               "Left Alt" },
    { "kLWIN",                  SDL_SCANCODE_LGUI,               "Left Windows" },
    { "kRCONTROL",              SDL_SCANCODE_RCTRL,              "Right Ctrl" },
    { "kRSHIFT",                SDL_SCANCODE_RSHIFT,             "Right Shift" },
    { "kRMENU",                 SDL_SCANCODE_RALT,               "Right Alt" },
    { "kRWIN",                  SDL_SCANCODE_RGUI,               "Right Windows" },

    { "kMODE",                  SDL_SCANCODE_MODE,               "Mode" },

    { "kAUDIONEXT",             SDL_SCANCODE_MEDIA_NEXT_TRACK,   "Audio Next" },
    { "kAUDIOPREV",             SDL_SCANCODE_MEDIA_PREVIOUS_TRACK, "Audio Prev" },
    { "kAUDIOSTOP",             SDL_SCANCODE_MEDIA_STOP,         "Audio Stop" },
    { "kAUDIOPLAY",             SDL_SCANCODE_MEDIA_PLAY_PAUSE,   "Audio Play" },
    { "kAUDIOMUTE",             SDL_SCANCODE_MUTE,               "Audio Mute" },

    { "kMEDIASELECT",           SDL_SCANCODE_MEDIA_SELECT,       "Media Select" },

    { "kNUMPAD_AC_SEARCH",      SDL_SCANCODE_AC_SEARCH,          "AC Search" },
    { "kNUMPAD_AC_HOME",        SDL_SCANCODE_AC_HOME,            "AC Home" },
    { "kNUMPAD_AC_BACK",        SDL_SCANCODE_AC_BACK,            "AC Back" },
    { "kNUMPAD_AC_FORWARD",     SDL_SCANCODE_AC_FORWARD,         "AC Forward" },
    { "kNUMPAD_AC_STOP",        SDL_SCANCODE_AC_STOP,            "AC Stop" },
    { "kNUMPAD_AC_REFRESH",     SDL_SCANCODE_AC_REFRESH,         "AC Refresh" },
    { "kNUMPAD_AC_BOOKMARKS",   SDL_SCANCODE_AC_BOOKMARKS,       "AC Bookmarks" },

    { "kEJECT",                 SDL_SCANCODE_MEDIA_EJECT,        "Eject" },
    { "kSLEEP",                 SDL_SCANCODE_SLEEP,              "Sleep" },

    // Accept legacy DirectInput names used by Dead Air configs and addons.
    { "kSYSRQ",                 SDL_SCANCODE_PRINTSCREEN,        "Print Screen" },
    { "kNEXT",                  SDL_SCANCODE_PAGEDOWN,           "Page Down" },
    { "kDECIMAL",               SDL_SCANCODE_KP_PERIOD,          "Numpad Period" },
    { "kAPPS",                  SDL_SCANCODE_APPLICATION,        "Application" },
    { "kKANA",                  SDL_SCANCODE_LANG3,              "Kana" },
    { "kCONVERT",               SDL_SCANCODE_INTERNATIONAL4,     "Convert" },
    { "kNOCONVERT",             SDL_SCANCODE_INTERNATIONAL5,     "No Convert" },
    { "kKANJI",                 SDL_SCANCODE_LANG2,              "Kanji" },
    { "kUNDERLINE",             SDL_SCANCODE_INTERNATIONAL1,     "Underline" },
    { "kCIRCUMFLEX",            SDL_SCANCODE_EQUALS,             "Circumflex" },
    { "kAT",                    SDL_SCANCODE_LEFTBRACKET,        "At" },
    { "kCOLON",                 SDL_SCANCODE_APOSTROPHE,         "Colon" },
    { "kAX",                    SDL_SCANCODE_INTERNATIONAL8,     "AX" },
    { "kUNLABELED",             SDL_SCANCODE_INTERNATIONAL9,     "Unlabeled" },

    { "mouse1",                 MOUSE_1,                         "Left mouse button" },
    { "mouse2",                 MOUSE_2,                         "Right mouse button" },
    { "mouse3",                 MOUSE_3,                         "Mouse wheel button" },
    { "mouse4",                 MOUSE_4,                         "Mouse X1" },
    { "mouse5",                 MOUSE_5,                         "Mouse X2" },
    { "mouse6",                 MOUSE_6,                         "Mouse 6" },
    { "mouse7",                 MOUSE_7,                         "Mouse 7" },
    { "mouse8",                 MOUSE_8,                         "Mouse 8" },

    { "gpA",                    XR_CONTROLLER_BUTTON_A,             "A" },
    { "gpB",                    XR_CONTROLLER_BUTTON_B,             "B" },
    { "gpX",                    XR_CONTROLLER_BUTTON_X,             "X" },
    { "gpY",                    XR_CONTROLLER_BUTTON_Y,             "Y" },
    { "gpBACK",                 XR_CONTROLLER_BUTTON_BACK,          "Back" },
    { "gpGUIDE",                XR_CONTROLLER_BUTTON_GUIDE,         "Guide" },
    { "gpSTART",                XR_CONTROLLER_BUTTON_START,         "Start" },
    { "gpLEFT_STICK",           XR_CONTROLLER_BUTTON_LEFTSTICK,     "Left Stick Press" },
    { "gpRIGHT_STICK",          XR_CONTROLLER_BUTTON_RIGHTSTICK,    "Right Stick Press" },
    { "gpLEFT_SHOULDER",        XR_CONTROLLER_BUTTON_LEFTSHOULDER,  "Left Shoulder" },
    { "gpRIGHT_SHOULDER",       XR_CONTROLLER_BUTTON_RIGHTSHOULDER, "Right Shoulder" },
    { "gpDPAD_UP",              XR_CONTROLLER_BUTTON_DPAD_UP,       "D-Pad Up" },
    { "gpDPAD_DOWN",            XR_CONTROLLER_BUTTON_DPAD_DOWN,     "D-Pad Down" },
    { "gpDPAD_LEFT",            XR_CONTROLLER_BUTTON_DPAD_LEFT,     "D-Pad Left" },
    { "gpDPAD_RIGHT",           XR_CONTROLLER_BUTTON_DPAD_RIGHT,    "D-Pad Right" },
    { "gpMISC1",                XR_CONTROLLER_BUTTON_MISC1,         "Misc1" },
    { "gpPADDLE_P1",            XR_CONTROLLER_BUTTON_PADDLE1,       "Paddle 1" },
    { "gpPADDLE_P2",            XR_CONTROLLER_BUTTON_PADDLE2,       "Paddle 2" },
    { "gpPADDLE_P3",            XR_CONTROLLER_BUTTON_PADDLE3,       "Paddle 3" },
    { "gpPADDLE_P4",            XR_CONTROLLER_BUTTON_PADDLE4,       "Paddle 4" },
    { "gpTOUCHPAD",             XR_CONTROLLER_BUTTON_TOUCHPAD,      "Touchpad" },

    { "gpAXIS_LEFT",            XR_CONTROLLER_AXIS_LEFT,            "Left Stick Move" },
    { "gpAXIS_RIGHT",           XR_CONTROLLER_AXIS_RIGHT,           "Right Stick Move" },
    { "gpAXIS_TRIGGER_LEFT",    XR_CONTROLLER_AXIS_TRIGGER_LEFT,    "Left Trigger" },
    { "gpAXIS_TRIGGER_RIGHT",   XR_CONTROLLER_AXIS_TRIGGER_RIGHT,   "Right Trigger" },

    { nullptr,                  -1,                                 "(null)" }
};
// clang-format on

void initialize_bindings()
{
    for (size_t idx = 0; idx < kLASTACTION; ++idx)
    {
        R_ASSERT3(actions[idx].id == (EGameActions)idx,
            make_string("actions array and EGameActions IDs mismatch: %s has index %zu, but correct index is %u",
                 actions[idx].action_name, idx, actions[idx].id).c_str(),
            "Did you added action to EGameActions enum, but didn't added it to 'actions' array in the correct place?"
        );
        g_key_bindings[idx].m_action = &actions[idx];
    }
    for (size_t added = 0; added < AddedActions::Most; ++added)
        g_key_bindings[kLASTACTION + added].m_action = &AddedActions::At(added);
}

static xr_string NameOfKey(const keyboard_key& key)
{
    string128 buff;
    buff[0] = 0;
    if (pInput->GetKeyName(key.dik, buff, sizeof(buff)))
        return buff;

    // What no keyboard layout names (mouse and gamepad buttons): the short name the text
    // files give (st_key_mouse1 is "LMB" in English), the table's English one otherwise.
    // A gamepad's button goes by what is printed on the gamepad in use: st_key_ps_gpA, st_key_nx_gpA.
    const auto named = [&key](pcstr maker) -> xr_string
    {
        string64 id;
        xr_sprintf(id, "st_key_%s%s", maker, key.key_name);
        const shared_str local = StringTable().translate(id);
        return local.size() && xr_strcmp(local.c_str(), id) != 0 ? xr_string(local.c_str()) : xr_string();
    };
    pcstr maker = "";
    if (key.dik > XR_CONTROLLER_BUTTON_INVALID)
    {
        const auto family = pInput->GetGamepadFamily();
        maker = family == GamepadFamily::PlayStation ? "ps_" : family == GamepadFamily::Nintendo ? "nx_" : "";
    }
    xr_string name = maker[0] ? named(maker) : xr_string();
    if (name.empty())
        name = named("");
    return name.empty() ? xr_string(key.english_name) : name;
}

pcstr KeyLocalName(const keyboard_key& key)
{
    if (!g_remapped || !pInput)
        return key.english_name;

    struct Name
    {
        NameSources made_of;
        xr_string text;
    };
    static Name names[std::size(keyboards)];
    Name& name = names[&key - keyboards];
    const NameSources now{ .texts = CStringTable::Revision(), .layout = g_layout_stamp };
    if (std::exchange(name.made_of, now) != now)
        name.text = NameOfKey(key);
    return name.text.c_str();
}

static void TranslateBinding(const key_binding& keyBinding, action_binding_desc& actionBinding)
{
    // Keyboard & mouse
    if (keyBinding.m_keyboard[0] || keyBinding.m_keyboard[1])
    {
        const auto& prim = keyBinding.m_keyboard[0];
        const auto& sec  = keyBinding.m_keyboard[1];

        strconcat(actionBinding.keyboard_mouse,
                  prim        ? KeyLocalName(*prim) : "",
                  sec && prim ? ", "                : "",
                  sec         ? KeyLocalName(*sec)  : "");
    }
    else
    {
        xr_strcpy(actionBinding.keyboard_mouse, StringTable().translate("st_key_notbinded").c_str());
    }

    // Gamepad
    if (keyBinding.m_keyboard[2])
    {
        xr_strcpy(actionBinding.controller, KeyLocalName(*keyBinding.m_keyboard[2]));
    }
    else
    {
        xr_strcpy(actionBinding.controller, StringTable().translate("st_key_notbinded").c_str());
    }
}

EGameActions ActionNameToId(pcstr name, bool silent /*= false*/)
{
    if (const game_action* action = ActionNameToPtr(name, silent))
        return action->id;

    return kNOTBINDED;
}

game_action* ActionNameToPtr(pcstr name, [[maybe_unused]] bool silent /*= false*/)
{
    R_ASSERT1_CURE(name, return nullptr);

    size_t idx = 0;
    while (actions[idx].action_name)
    {
        if (!xr_stricmp(name, actions[idx].action_name))
            return &actions[idx];
        ++idx;
    }
    if (game_action* const added = AddedActions::Find(name))
        return added;
    if (!silent)
        Msg("! [ActionNameToPtr] cant find corresponding 'id' for '%s'", name);
    return nullptr;
}

bool IsBinded(EGameActions action_id, int dik, EKeyContext context /*= EKeyContext::Undefined*/)
{
    const size_t index = IndexOf(action_id);
    if (index == bindings_count || g_key_bindings[index].m_action->key_context != context)
        return false;

    return std::ranges::any_of(g_key_bindings[index].m_keyboard,
        [dik](const keyboard_key* key) { return key && key->dik == dik; });
}

keyboard_key* GetActionKey(EGameActions action_id, int idx)
{
    const size_t index = IndexOf(action_id);
    if (index == bindings_count || idx < 0 || idx >= bindtypes_count)
        return nullptr;
    return g_key_bindings[index].m_keyboard[idx];
}

int GetActionDik(EGameActions action_id, int idx)
{
    for (int i = idx == -1 ? 0 : idx; i < bindtypes_count; ++i)
    {
        if (const keyboard_key* key = GetActionKey(action_id, i))
            return key->dik;
        if (idx != -1)
            break;
    }
    return SDL_SCANCODE_UNKNOWN;
}

pcstr DikToKeyname(int dik)
{
    if (const keyboard_key* kb = DikToPtr(dik, true))
        return kb->key_name;
    return nullptr;
}

keyboard_key* DikToPtr(int dik, [[maybe_unused]] bool silent)
{
    int idx = 0;
    while (keyboards[idx].key_name)
    {
        keyboard_key& kb = keyboards[idx];
        if (kb.dik == dik)
            return &keyboards[idx];

        ++idx;
    }

    if (!silent)
        Msg("! [DikToPtr] cant find corresponding 'keyboard_key' for dik '%d'", dik);

    return nullptr;
}

int KeynameToDik(pcstr name, bool silent /*= false*/)
{
    if (const keyboard_key* kb = KeynameToPtr(name, silent))
        return kb->dik;
    return SDL_SCANCODE_UNKNOWN;
}

keyboard_key* KeynameToPtr(pcstr name, [[maybe_unused]] bool silent /*= false*/)
{
    R_ASSERT1_CURE(name, return nullptr);

    size_t idx = 0;
    while (keyboards[idx].key_name)
    {
        keyboard_key& kb = keyboards[idx];
        if (!xr_stricmp(name, kb.key_name))
            return &keyboards[idx];
        ++idx;
    }

    if (!silent)
        Msg("! [KeynameToPtr] cant find corresponding 'keyboard_key' for keyname %s", name);
    return nullptr;
}

// Two actions may share a key unless both answer it in one context. An action of the network game answers none.
bool CanShareKey(const game_action& a, const game_action& b)
{
    return a.retired || b.retired || a.key_context != b.key_context;
}

EGameActions GetBindedAction(int dik, EKeyContext context /*= EKeyContext::Undefined*/)
{
    return g_action_map.Of(dik, context);
}

pcstr GetActionBinding(EGameActions action)
{
    const size_t index = IndexOf(action);
    // Before the first key is bound there is nothing to say of any.
    if (index == bindings_count || !g_bindings_stamp)
        return "";

    auto& binding = g_action_bindings[index];
    const NameSources now{ .texts = CStringTable::Revision(), .layout = g_layout_stamp, .bindings = g_bindings_stamp };
    if (std::exchange(binding.made_of, now) != now)
        TranslateBinding(g_key_bindings[index], binding);

    switch (pInput->GetCurrentInputType())
    {
    default:
        NODEFAULT;
        [[fallthrough]];
    case CInput::KeyboardMouse:
        return binding.keyboard_mouse;
    case CInput::Controller:
        return binding.controller;
    }
}

EGameActions PlainAction(EGameActions action)
{
    switch (action)
    {
    case kAIM_LEAN_LEFT: return kL_LOOKOUT;
    case kAIM_LEAN_RIGHT: return kR_LOOKOUT;
    case kAIM_ZOOM_IN: return kWPN_ZOOM_INC;
    case kAIM_ZOOM_OUT: return kWPN_ZOOM_DEC;
    case kAIM_FIREMODE: return kWPN_FIREMODE_NEXT;
    case kAIM_WPN_FUNC: return kWPN_FUNC;
    case kAIM_WPN_NEXT: return kWPN_NEXT;
    case kVEHICLE_THROTTLE: return kFWD;
    case kVEHICLE_BRAKE: return kBACK;
    case kVEHICLE_GEAR_UP: return kACCEL;
    case kVEHICLE_GEAR_DOWN: return kCROUCH;
    case kVEHICLE_ENGINE: return kENGINE;
    default: return action;
    }
}

static class KeyMapWatcher final : public pureKeyMapChanged
{
public:
    void Initialize()
    {
        pInput->RegisterKeyMapChangeWatcher(this);
    }

    void Destroy()
    {
        if (pInput) // XXX: this check should not exist
            pInput->RemoveKeyMapChangeWatcher(this);
    }

    void OnKeyMapChanged() override
    {
        ++g_layout_stamp;
    }
} s_keymap_watcher;

ConsoleBindCmds g_consoleBindCmds;

// What default_controls left bound, its file included.
static keyboard_key* g_default_keys[bindings_count][bindtypes_count];

keyboard_key* GetDefaultActionKey(EGameActions action_id, int idx)
{
    const size_t index = IndexOf(action_id);
    if (index == bindings_count || idx < 0 || idx >= bindtypes_count)
        return nullptr;
    return g_default_keys[index][idx];
}

static bool g_reading_defaults; // the file of default_controls

// The binding a line of the settings speaks of, bindings_count: of none. The keys of an action that is missing with its module
// are kept for the day it is back.
static size_t BindingOfLine(pcstr command, pcstr name, pcstr key)
{
    if (const game_action* const action = ActionNameToPtr(name, true))
        return IndexOf(action->id);
    if (!CCC_LoadCFG::Loading() || g_reading_defaults || !g_kept_bindings.Keep(command, name, key))
        Msg("! [%s] there is no action '%s'", command, name);
    return bindings_count;
}

static bool HoldsChosenKey(const key_binding& binding, size_t idx, const keyboard_key* keyboard)
{
    const auto& defaults = g_default_keys[idx];
    return std::find(std::begin(binding.m_keyboard), std::end(binding.m_keyboard), keyboard) != std::end(binding.m_keyboard) &&
        std::find(std::begin(defaults), std::end(defaults), keyboard) == std::end(defaults);
}

// The gamepad's buttons have moved. A settings file names every button where it lay then: those lines are the old default
// and not a choice of the player's. The file says before its gamepad lines which layout it was written with; without a word
// of it, it is one of before 1.7.0.
constexpr int GamepadLayout = 3;
static int g_file_gamepad_layout = 1;

static bool OldGamepadDefault(size_t action, int key)
{
    if (g_file_gamepad_layout < 3 && action == kTORCH && key == XR_CONTROLLER_BUTTON_RIGHTSTICK)
        return true;
    if (g_file_gamepad_layout >= 2)
        return false;
    return (action == kACTIVE_JOBS && key == XR_CONTROLLER_BUTTON_LEFTSHOULDER) ||
        (action == kSCORES && key == XR_CONTROLLER_BUTTON_LEFTSTICK) ||
        (action == kENTER && key == XR_CONTROLLER_BUTTON_START) || (action == kQUIT && key == XR_CONTROLLER_BUTTON_BACK);
}

class CCC_GamepadLayout : public IConsole_Command
{
public:
    CCC_GamepadLayout(pcstr name) : IConsole_Command(name) {}
    void Execute(pcstr number) override { g_file_gamepad_layout = std::max(atoi(number), 2); }
    void Save(IWriter*) override {}
};

class CCC_Bind : public IConsole_Command
{
    int m_workIdx;

    // A file written before two actions could not share a key names it for both. The one the player moved there keeps
    // it, whatever the order of the lines: the other only has it by default. A module's action yields with any key: while the
    // module was off, the player may have given it to another.
    bool YieldsInFile(size_t actionId, const keyboard_key* keyboard) const
    {
        if (!CCC_LoadCFG::Loading() || (actionId < kLASTACTION && g_default_keys[actionId][m_workIdx] != keyboard))
            return false;

        const game_action& action = *g_key_bindings[actionId].m_action;
        for (size_t idx = 0; idx < BindingsInUse(); ++idx)
        {
            const key_binding& binding = g_key_bindings[idx];
            if (idx != actionId && !CanShareKey(*binding.m_action, action) && HoldsChosenKey(binding, idx, keyboard))
                return true;
        }
        return false;
    }

public:
    CCC_Bind(LPCSTR n, int idx) : IConsole_Command(n), m_workIdx(idx) {};

    void Execute(LPCSTR args) override
    {
        string256 action;
        string256 key;
        *action = 0;
        *key = 0;

        scan(args, action, key);
        if (!*action)
            return;

        if (!*key)
            return;

        if (!g_remapped)
        {
            s_keymap_watcher.Initialize();
            ++g_layout_stamp;
            g_remapped = true;
        }

        const size_t actionId = BindingOfLine(cName, action, key);
        if (actionId == bindings_count)
            return;

        keyboard_key* keyboard = KeynameToPtr(key);
        if (!keyboard)
            return;

        if (m_workIdx == 2 && CCC_LoadCFG::Loading() && OldGamepadDefault(actionId, keyboard->dik))
            return;

        key_binding* currBinding = &g_key_bindings[actionId];

        if (YieldsInFile(actionId, keyboard))
        {
            currBinding->m_keyboard[m_workIdx] = nullptr;
            BindingsChanged();
            return;
        }

        currBinding->m_keyboard[m_workIdx] = keyboard;
        if (!CCC_LoadCFG::Loading() && currBinding->m_action->key_context == EKeyContext::Undefined)
            g_kept_bindings.Forget(keyboard->key_name);

        for (size_t idx = 0; idx < BindingsInUse(); ++idx)
        {
            key_binding* binding = &g_key_bindings[idx];
            if (binding == currBinding)
                continue;

            if (CanShareKey(*binding->m_action, *currBinding->m_action))
                continue;

            for (auto& bound : binding->m_keyboard)
            {
                if (bound == keyboard)
                    bound = nullptr;
            }
        }

        BindingsChanged();
    }

    void Save(IWriter* f) override
    {
        if (m_workIdx == 0)
            f->w_printf("default_controls\r\n");
        else if (m_workIdx == 2)
            f->w_printf("bind_gpad_layout %d\r\n", GamepadLayout);

        for (size_t idx = 0; idx < BindingsInUse(); ++idx)
        {
            key_binding* binding = &g_key_bindings[idx];
            // A module may come with another default, and the game may need the key: the file has what the player chose.
            const bool by_default = idx >= kLASTACTION && binding->m_keyboard[m_workIdx] == g_default_keys[idx][m_workIdx];
            if (binding->m_keyboard[m_workIdx] && !by_default)
                f->w_printf("%s %s %s\r\n", cName, binding->m_action->action_name, binding->m_keyboard[m_workIdx]->key_name);
        }
        g_kept_bindings.Save(cName, *f);
    }
};

class CCC_UnBind : public IConsole_Command
{
    int m_workIdx;

public:
    CCC_UnBind(LPCSTR n, int idx) : IConsole_Command(n), m_workIdx(idx) { bEmptyArgsHandled = true; };

    void Execute(LPCSTR args) override
    {
        const size_t action = BindingOfLine(cName, args, nullptr);
        if (action == bindings_count)
            return;
        g_key_bindings[action].m_keyboard[m_workIdx] = nullptr;
        BindingsChanged();
    }

    // What stands without the key it has by default: default_controls of the file gives it back otherwise.
    void Save(IWriter* f) override
    {
        for (size_t idx = 0; idx < BindingsInUse(); ++idx)
        {
            const key_binding& binding = g_key_bindings[idx];
            if (!binding.m_keyboard[m_workIdx] && g_default_keys[idx][m_workIdx])
                f->w_printf("%s %s\r\n", cName, binding.m_action->action_name);
        }
        g_kept_bindings.Save(cName, *f);
    }
};

class CCC_ListActions : public IConsole_Command
{
public:
    CCC_ListActions(LPCSTR n) : IConsole_Command(n) { bEmptyArgsHandled = true; };

    void Execute(LPCSTR args) override
    {
        Log("- --- Action list start ---");
        for (size_t idx = 0; idx < BindingsInUse(); ++idx)
        {
            key_binding* binding = &g_key_bindings[idx];
            Log("-", binding->m_action->action_name);
        }
        Log("- --- Action list end   ---");
    }
};

class CCC_UnBindAll : public IConsole_Command
{
public:
    CCC_UnBindAll(LPCSTR n) : IConsole_Command(n) { bEmptyArgsHandled = true; };

    void Execute(LPCSTR args) override
    {
        for (size_t idx = 0; idx < BindingsInUse(); ++idx)
        {
            key_binding* binding = &g_key_bindings[idx];
            for (u8 i = 0; i < bindtypes_count; ++i)
                binding->m_keyboard[i] = nullptr;
        }
        BindingsChanged();
        g_kept_bindings.Clear();
        g_consoleBindCmds.clear();
    }
};

class CCC_DefControls : public CCC_UnBindAll
{
    struct binding
    {
        EGameActions action;
        int keys[bindtypes_count];
    };

    // clang-format off
    constexpr static binding predefined_bindings[] =
    {
        { kLOOK_AROUND,             { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_RIGHT } },
        { kMOVE_AROUND,             { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_LEFT } },

        { kWPN_FIRE,                { MOUSE_1,              SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_TRIGGER_RIGHT } },
        { kWPN_ZOOM,                { MOUSE_2,              SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_TRIGGER_LEFT } },

        { kINVENTORY,               { SDL_SCANCODE_I,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_RIGHTSHOULDER } },
        { kACTIVE_JOBS,             { SDL_SCANCODE_P,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_BACK } },
        { kMAP,                     { SDL_SCANCODE_M,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_TOUCHPAD } },
        { kWEAPON_WHEEL,            { SDL_SCANCODE_Z,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_LEFTSHOULDER } },
        { kCONTACTS,                { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },

        { kJUMP,                    { SDL_SCANCODE_SPACE,   SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_A } },
        { kCROUCH_TOGGLE,           { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_B } },
        { kWPN_RELOAD,              { SDL_SCANCODE_R,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_X } },
        { kUSE,                     { SDL_SCANCODE_F,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_Y } },

        { kTORCH,                   { SDL_SCANCODE_L,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        // The strike with the knife or the butt (xr_actor.script).
        { kWPN_4,                   { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_RIGHTSTICK } },
        { kSPRINT_TOGGLE,           { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_LEFTSTICK } },
        { kSCORES,                  { SDL_SCANCODE_TAB,     SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_MISC1 } },
        { kTELL_AROUND,             { SDL_SCANCODE_HOME,    SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        { kPHOTO_MODE,              { SDL_SCANCODE_F11,     SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },

        { kENTER,                   { SDL_SCANCODE_RETURN,  SDL_SCANCODE_KP_ENTER,      XR_CONTROLLER_BUTTON_INVALID } },
        { kQUIT,                    { SDL_SCANCODE_ESCAPE,  SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_START } },

        // While aiming:
        { kAIM_LEAN_LEFT,           { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_DPAD_LEFT } },
        { kAIM_LEAN_RIGHT,          { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_DPAD_RIGHT } },
        { kAIM_ZOOM_IN,             { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_DPAD_UP } },
        { kAIM_ZOOM_OUT,            { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_DPAD_DOWN } },
        { kAIM_FIREMODE,            { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_RIGHTSHOULDER } },
        { kAIM_WPN_FUNC,            { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_Y } },
        { kAIM_WPN_NEXT,            { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_LEFTSHOULDER } },

        { kQUICK_USE_1,             { SDL_SCANCODE_F1,      SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_DPAD_UP } },
        { kQUICK_USE_2,             { SDL_SCANCODE_F2,      SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_DPAD_LEFT } },
        { kQUICK_USE_3,             { SDL_SCANCODE_F3,      SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_DPAD_RIGHT } },
        { kQUICK_USE_4,             { SDL_SCANCODE_F4,      SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_DPAD_DOWN } },

        // In a vehicle:
        { kVEHICLE_THROTTLE,        { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_TRIGGER_RIGHT } },
        { kVEHICLE_BRAKE,           { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_TRIGGER_LEFT } },
        { kVEHICLE_GEAR_UP,         { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_DPAD_UP } },
        { kVEHICLE_GEAR_DOWN,       { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_DPAD_DOWN } },
        { kVEHICLE_ENGINE,          { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_X } },
        { kVEHICLE_CAMERA,          { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_B } },
        { kVEHICLE_NEXT_SEAT,       { SDL_SCANCODE_X,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_LEFTSHOULDER } },

        // Contextual actions:
        // UI
        { kUI_MOVE,                 { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_RIGHT } },
        { kUI_MOVE_LEFT,            { SDL_SCANCODE_A,       SDL_SCANCODE_LEFT,          XR_CONTROLLER_BUTTON_DPAD_LEFT } },
        { kUI_MOVE_RIGHT,           { SDL_SCANCODE_D,       SDL_SCANCODE_RIGHT,         XR_CONTROLLER_BUTTON_DPAD_RIGHT } },
        { kUI_MOVE_UP,              { SDL_SCANCODE_W,       SDL_SCANCODE_UP,            XR_CONTROLLER_BUTTON_DPAD_UP } },
        { kUI_MOVE_DOWN,            { SDL_SCANCODE_S,       SDL_SCANCODE_DOWN,          XR_CONTROLLER_BUTTON_DPAD_DOWN } },

        { kUI_MOVE_SECONDARY,       { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_LEFT } },

        { kUI_CLICK_1,              { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_TRIGGER_RIGHT } },
        { kUI_CLICK_2,              { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_TRIGGER_LEFT } },

        { kUI_ACCEPT,               { SDL_SCANCODE_RETURN,  SDL_SCANCODE_F,             XR_CONTROLLER_BUTTON_A } },
        { kUI_BACK,                 { SDL_SCANCODE_ESCAPE,  SDL_SCANCODE_G,             XR_CONTROLLER_BUTTON_B } },
        { kUI_ACTION_1,             { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_Y,             XR_CONTROLLER_BUTTON_X } },
        { kUI_ACTION_2,             { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_N,             XR_CONTROLLER_BUTTON_Y } },

        { kUI_TAB_PREV,             { SDL_SCANCODE_Q,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_LEFTSHOULDER } },
        { kUI_TAB_NEXT,             { SDL_SCANCODE_E,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_RIGHTSHOULDER } },

        { kUI_BUTTON_1,             { SDL_SCANCODE_1,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        { kUI_BUTTON_2,             { SDL_SCANCODE_2,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        { kUI_BUTTON_3,             { SDL_SCANCODE_3,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        { kUI_BUTTON_4,             { SDL_SCANCODE_4,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        { kUI_BUTTON_5,             { SDL_SCANCODE_5,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        { kUI_BUTTON_6,             { SDL_SCANCODE_6,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        { kUI_BUTTON_7,             { SDL_SCANCODE_7,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        { kUI_BUTTON_8,             { SDL_SCANCODE_8,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        { kUI_BUTTON_9,             { SDL_SCANCODE_9,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
        { kUI_BUTTON_0,             { SDL_SCANCODE_0,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },

        // PDA:
        { kPDA_MAP_MOVE,            { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_RIGHT } },
        { kPDA_MAP_MOVE_LEFT,       { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_LEFT,          XR_CONTROLLER_BUTTON_INVALID } },
        { kPDA_MAP_MOVE_RIGHT,      { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_RIGHT,         XR_CONTROLLER_BUTTON_INVALID } },
        { kPDA_MAP_MOVE_UP,         { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UP,            XR_CONTROLLER_BUTTON_INVALID } },
        { kPDA_MAP_MOVE_DOWN,       { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_DOWN,          XR_CONTROLLER_BUTTON_INVALID } },

        { kPDA_MAP_ZOOM_IN,         { SDL_SCANCODE_Z,       SDL_SCANCODE_KP_PLUS,       XR_CONTROLLER_AXIS_TRIGGER_RIGHT } },
        { kPDA_MAP_ZOOM_OUT,        { SDL_SCANCODE_C,       SDL_SCANCODE_KP_MINUS,      XR_CONTROLLER_AXIS_TRIGGER_LEFT } },
        { kPDA_MAP_ZOOM_RESET,      { SDL_SCANCODE_X,       SDL_SCANCODE_KP_0,          XR_CONTROLLER_BUTTON_INVALID } },

        { kPDA_MAP_SHOW_ACTOR,      { SDL_SCANCODE_R,       SDL_SCANCODE_KP_COMMA,      XR_CONTROLLER_BUTTON_RIGHTSTICK } },
        { kPDA_MAP_SHOW_LEGEND,     { SDL_SCANCODE_V,       SDL_SCANCODE_KP_MULTIPLY,   XR_CONTROLLER_BUTTON_INVALID } },

        { kPDA_FILTER_TOGGLE,       { SDL_SCANCODE_B,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_Y } },

        // Talk:
        { kTALK_SWITCH_TO_TRADE,    { SDL_SCANCODE_X,       SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_X } },
        { kTALK_LOG_SCROLL,         { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_AXIS_RIGHT } },
        { kTALK_LOG_SCROLL_UP,      { SDL_SCANCODE_Q,       SDL_SCANCODE_PAGEUP,        SDL_SCANCODE_UNKNOWN } },
        { kTALK_LOG_SCROLL_DOWN,    { SDL_SCANCODE_E,       SDL_SCANCODE_PAGEDOWN,      SDL_SCANCODE_UNKNOWN } },

        { kEDITOR,                  { SDL_SCANCODE_UNKNOWN, SDL_SCANCODE_UNKNOWN,       XR_CONTROLLER_BUTTON_INVALID } },
    };
    // clang-format on

    // The keys the modules ask for, where they are free: a key another action answers stays that action's, and the module's
    // waits until the player gives it one.
    static void BindAdded()
    {
        static std::array<u8, AddedActions::Most> told{};
        for (size_t added = 0; added < AddedActions::Count(); ++added)
        {
            key_binding& binding = g_key_bindings[kLASTACTION + added];
            const AddedActions::Keys& keys = AddedActions::DefaultKeys(added);
            for (size_t i = 0; i < bindtypes_count; ++i)
            {
                if (!keys[i] || binding.m_keyboard[i])
                    continue;
                const auto in_use = std::span(g_key_bindings).first(BindingsInUse());
                const auto holder = std::ranges::find_if(in_use, [&](const key_binding& other)
                {
                    return &other != &binding && !CanShareKey(*other.m_action, *binding.m_action) &&
                        std::ranges::find(other.m_keyboard, keys[i]) != std::end(other.m_keyboard);
                });
                if (holder == in_use.end())
                    binding.m_keyboard[i] = keys[i];
                else if (!(std::exchange(told[added], u8(told[added] | 1u << i)) & 1u << i))
                    Msg("* the action [%s] has no default key: %s is [%s]'s", binding.m_action->action_name, keys[i]->key_name,
                        holder->m_action->action_name);
            }
        }
        BindingsChanged();
    }

public:
    CCC_DefControls(LPCSTR n) : CCC_UnBindAll(n) {}

    void Execute(LPCSTR args) override
    {
        CCC_UnBindAll::Execute(args);
        g_file_gamepad_layout = 1;
        std::memset(g_default_keys, 0, sizeof(g_default_keys));

        for (const auto& [action, keys] : predefined_bindings)
        {
            key_binding& binding = g_key_bindings[action];

            for (u8 i = 0; i < bindtypes_count; ++i)
            {
                if (!binding.m_keyboard[i])
                    binding.m_keyboard[i] = DikToPtr(keys[i], true);
            }
        }
        BindingsChanged();

        string_path cfg, cmd;
        FS.update_path(cfg, "$game_config$", "default_controls.ltx");
        strconcat(cmd, "cfg_load", " ", cfg);
        g_reading_defaults = true;
        Console->Execute(cmd);
        g_reading_defaults = false;
        BindAdded();

        for (size_t idx = 0; idx < BindingsInUse(); ++idx)
            std::copy_n(g_key_bindings[idx].m_keyboard, bindtypes_count, g_default_keys[idx]);
    }
};

class CCC_BindList : public IConsole_Command
{
public:
    CCC_BindList(LPCSTR n) : IConsole_Command(n) { bEmptyArgsHandled = true; };

    void Execute(LPCSTR args) override
    {
        Log("- --- Bind list start ---");
        string512 buff;

        for (size_t idx = 0; idx < BindingsInUse(); ++idx)
        {
            key_binding* binding = &g_key_bindings[idx];
            xr_sprintf(buff, "[%s] primary is[%s] secondary is[%s] pad button is[%s]", binding->m_action->action_name,
                (binding->m_keyboard[0]) ? KeyLocalName(*binding->m_keyboard[0]) : "NULL",
                (binding->m_keyboard[1]) ? KeyLocalName(*binding->m_keyboard[1]) : "NULL",
                (binding->m_keyboard[2]) ? KeyLocalName(*binding->m_keyboard[2]) : "NULL");
            Log(buff);
        }
        Log("- --- Bind list end   ---");
    }
};

class CCC_BindConsoleCmd : public IConsole_Command
{
public:
    CCC_BindConsoleCmd(LPCSTR n) : IConsole_Command(n) {};

    void Execute(LPCSTR args) override
    {
        string512 consoleCmd;
        string256 key;
        int cnt = _GetItemCount(args, ' ');
        _GetItems(args, 0, cnt - 1, consoleCmd, ' ');
        _GetItem(args, cnt - 1, key, ' ');

        if (const int dik = KeynameToDik(key))
            g_consoleBindCmds.bind(dik, consoleCmd);
    }

    void Save(IWriter* f) override { g_consoleBindCmds.save(f); }
};

class CCC_UnBindConsoleCmd : public IConsole_Command
{
public:
    CCC_UnBindConsoleCmd(LPCSTR n) : IConsole_Command(n) { bEmptyArgsHandled = false; };

    void Execute(LPCSTR args) override
    {
        int dik = KeynameToDik(args);
        g_consoleBindCmds.unbind(dik);
    }
};

void ConsoleBindCmds::bind(int dik, LPCSTR n)
{
    con_cmd& c = m_bindConsoleCmds[dik];
    c.cmd = n;
}

void ConsoleBindCmds::unbind(int dik)
{
    xr_map<int, con_cmd>::iterator it = m_bindConsoleCmds.find(dik);
    if (it == m_bindConsoleCmds.end())
        return;

    m_bindConsoleCmds.erase(it);
}

void ConsoleBindCmds::clear() { m_bindConsoleCmds.clear(); }

bool ConsoleBindCmds::execute(int dik)
{
    xr_map<int, con_cmd>::iterator it = m_bindConsoleCmds.find(dik);
    if (it == m_bindConsoleCmds.end())
        return false;

    Console->Execute(it->second.cmd.c_str());
    return true;
}

void ConsoleBindCmds::save(IWriter* f)
{
    xr_map<int, con_cmd>::iterator it = m_bindConsoleCmds.begin();

    for (; it != m_bindConsoleCmds.end(); ++it)
    {
        pcstr keyname = DikToKeyname(it->first);
        f->w_printf("bind_console %s %s\n", it->second.cmd.c_str(), keyname);
    }
}

void CCC_RegisterInput()
{
    initialize_bindings();
    CMD2(CCC_Bind, "bind", 0);
    CMD2(CCC_Bind, "bind_sec", 1);
    CMD2(CCC_Bind, "bind_gpad", 2);
    CMD1(CCC_GamepadLayout, "bind_gpad_layout");
    CMD2(CCC_UnBind, "unbind", 0);
    CMD2(CCC_UnBind, "unbind_sec", 1);
    CMD2(CCC_UnBind, "unbind_gpad", 2);
    CMD1(CCC_UnBindAll, "unbindall");
    CMD1(CCC_DefControls, "default_controls");
    CMD1(CCC_ListActions, "list_actions");

    CMD1(CCC_BindList, "bind_list");
    CMD1(CCC_BindConsoleCmd, "bind_console");
    CMD1(CCC_UnBindConsoleCmd, "unbind_console");
};

void CCC_DeregisterInput()
{
    if (g_remapped)
        s_keymap_watcher.Destroy();
}
