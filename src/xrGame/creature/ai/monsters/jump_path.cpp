// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The path of a monster that corrects its leap in the air.
#include "StdAfx.h"

#include "object/PHMovementControl.h"

#include "creature/ai/monsters/basemonster/base_monster.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrCore/_vector3d_ext.h"
#include "xrPhysics/PHCharacter.h"
#include "creature/ai/monsters/control_jump.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "Common/world/BodyFrame.h"
#include "base/detail_path_manager_space.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"
#include "xrNav/Path.h"

namespace
{
// configs\engine\beast_leap.ltx
struct LeapAim
{
    float within; // degrees
    float correction;

    void Read(const Tuning::Section& in)
    {
        in(within, "within");
        in(correction, "correction");
    }
};
const Tuning::Table<LeapAim> g_leap_aim{"engine_beast_leap_aim"};
} // namespace

bool CPHMovementControl::MakeJumpPath(
    xr_vector<DetailPathManager::STravelPathPoint>& out_path, u32& travel_point, Fvector& out_deviation)
{
    if (!m_character->JumpState())
        return false;

    CBaseMonster* monster = smart_cast<CBaseMonster*>(pObject);
    if (!monster)
        return false;

    CControlJump* jump_control = monster->com_man().get_jump_control();
    if (!jump_control || !jump_control->in_auto_aim())
        return false;

    CEntityAlive const* const enemy = monster->EnemyMan.get_enemy();
    if (!enemy)
        return false;

    Fvector self_vel = {0, 0, 0};
    m_character->GetVelocity(self_vel);

    if (self_vel.magnitude() < 0.00001f)
        return false;

    Fvector const self_pos = monster->Position();
    Fvector const enemy_pos = enemy->Position();

    Fvector const self_to_enemy = enemy_pos - self_pos;

    if (angle_between_vectors(self_vel, self_to_enemy) > deg2rad(g_leap_aim->within))
        return false;

    Fvector const self_vel_normalized = normalize(self_vel);
    Fvector const self_to_enemy_projection_on_self_vel =
        self_vel_normalized * dotproduct(self_to_enemy, self_vel_normalized);
    Fvector const deviation = self_to_enemy - self_to_enemy_projection_on_self_vel;

    float const factor = jump_control->relative_time();

    out_deviation = Frame().flat(deviation * g_leap_aim->correction * factor);

    DetailPathManager::STravelPathPoint start_point, target_point;
    start_point.position = self_pos;
    start_point.vertex_id = monster->ai_location().level_vertex_id();
    start_point.velocity = 0;
    out_path.push_back(start_point);

    target_point.position = enemy_pos;
    target_point.vertex_id = enemy->ai_location().level_vertex_id();
    target_point.velocity = 0;
    out_path.push_back(target_point);
    travel_point = 0;

    return true;
}
