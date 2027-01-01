#pragma once
#include "xrPhysics/PHSynchronize.h"
#include "xrCommon/misc_math_types.h"
#include "xrCore/Tuning.h"

// configs\engine\player_voice.ltx.
struct PlayerVoice
{
    float height;

    void Read(const Tuning::Section& in) { in(height, "height"); }
};
inline const Tuning::Table<PlayerVoice> g_player_voice{"engine_player_voice"};

namespace ACTOR_DEFS
{
enum ESoundCcount
{
    //	SND_HIT_COUNT=8,
    SND_DIE_COUNT = 4
};

enum EActorCameras
{
    eacFirstEye = 0,
    eacLookAt,
    eacFreeLook,
    eacFixedLookAt,
    eacMaxCam
};
enum EDamages
{
    DAMAGE_FX_COUNT = 12
};

enum EMoveCommand
{
    mcFwd = (1ul << 0ul),
    mcBack = (1ul << 1ul),
    mcLStrafe = (1ul << 2ul),
    mcRStrafe = (1ul << 3ul),
    mcCrouch = (1ul << 4ul),
    mcAccel = (1ul << 5ul),
    mcTurn = (1ul << 6ul),
    mcJump = (1ul << 7ul),
    mcFall = (1ul << 8ul),
    mcLanding = (1ul << 9ul),
    mcLanding2 = (1ul << 10ul),
    mcClimb = (1ul << 11ul),
    mcSprint = (1ul << 12ul),
    mcLLookout = (1ul << 13ul),
    mcRLookout = (1ul << 14ul),
    // Water over ankle height under the feet. Not an input: the movement control owns the
    // depth and tells it from the baked water field, so nobody wishes for it.
    // Bit 15 is the last one the network packing keeps (Actor_Network.cpp masks to 0xffff).
    mcWade = (1ul << 15ul),
    mcAnyMove = (mcFwd | mcBack | mcLStrafe | mcRStrafe),
    mcLookout = (mcLLookout | mcRLookout),
};

// enum для определения действия над вещью на которую наведен в текущее время прицел.
// Используется для показа всплывающих динамических подсказок
enum EActorAction
{
    eaaNoAction = 0,
    eaaPickup,
    eaaTalk,
    eaaOpenDoor,
    eaaSearchCorpse,
};

using EActorSleep = const char*;
extern EActorSleep easCanSleepResult;
// The sections of what lies in the quick slots: the first are always there, a module may ask for more (player/QuickSlots.h).
inline constexpr size_t quick_slots_stock = 4, quick_slots_most = 10;
extern string32 g_quick_use_slots[quick_slots_most];

/*
//результат функции GoSleep у актера
enum EActorSleep
{
    easCanSleep			= 0,
    easNotSolidGround,
    easEnemies
};
*/

}; // namespace ACTOR_DEFS
