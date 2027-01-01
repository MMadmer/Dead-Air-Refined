#pragma once

#include "creature/ai/monsters/ai_monster_defs.h"

#include <variant>
#include "creature/ai/monsters/states/monster_ways.h"

struct SStateDataAction
{
    EAction action{ ACT_STAND_IDLE };
    u32 spec_params{};
    u32 time_out{};
    u32 sound_type{ u32(-1) };
    u32 sound_delay{ u32(-1) };
};

struct SStateDataMoveToPoint
{
    Fvector point{};
    u32 vertex{ u32(-1) };
    Fvector target_direction{};

    bool accelerated{};
    bool braking{};
    u8 accel_type{};

    float completion_dist{};

    SStateDataAction action{};
};

struct SStateDataMoveToPointEx : public SStateDataMoveToPoint
{
    u32 time_to_rebuild{ u32(-1) }; // ms; u32(-1): never, 0: as usual
};

struct SStateHideFromPoint
{
    Fvector point{};

    bool accelerated{};
    bool braking{};
    u8 accel_type{};

    float distance{ 1.0f };

    float cover_min_dist{ g_monster_ways->hides.x };
    float cover_max_dist{ g_monster_ways->hides.y };
    float cover_search_radius{ g_monster_ways->hides_search };

    SStateDataAction action{};
};

struct SStateDataLookToPoint
{
    Fvector point{};
    u32 face_delay{};
    SStateDataAction action{};
};

struct SStateDataActionLook : public SStateDataAction
{
    Fvector point{};
};

// What a state is told before it begins.
using StateParams = std::variant<SStateDataAction, SStateDataActionLook, SStateDataMoveToPoint, SStateDataMoveToPointEx,
    SStateHideFromPoint, SStateDataLookToPoint>;
