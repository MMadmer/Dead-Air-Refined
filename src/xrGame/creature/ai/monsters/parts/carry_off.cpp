// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/parts/carry_off.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/creature_kind.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "creature/ai/monsters/parts/veil.h"
#include "object/CharacterPhysicsSupport.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "xrPhysics/IPHCapture.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/creature_moves.h"
#include "creature/ai/monsters/monster_sound_defs.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "creature/sound_player.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrCore/Tuning.h"

namespace
{
struct CarryOffMotions
{
    shared_str seize, leap_begin, leap_fly, leap_end;
    void Read(const Tuning::Section& in)
    {
        in(seize, "seize");
        in(leap_begin, "leap_begin");
        in(leap_fly, "leap_fly");
        in(leap_end, "leap_end");
    }
};
const Tuning::Table<CarryOffMotions> g_carry_off{"engine_carry_off"};
} // namespace

void CarryOff::load(pcstr section)
{
    m_unhurt = pSettings->line_exist(section, "collision_hit_off");
    if (lends_leap())
        body.com_man().add_ability(ControlCom::eControlJump);
}

void CarryOff::reinit()
{
    if (lends_leap())
    {
        body.com_man().load_jump_data(g_carry_off->leap_begin.c_str(), nullptr, g_carry_off->leap_fly.c_str(),
            g_carry_off->leap_end.c_str(), u32(-1), MonsterMovement::eVelocityParameterJumpGround, 0);
    }
}

void CarryOff::update_frame()
{
    body.character_physics_support()->movement()->CollisionEnable(!m_passes_through);
}

bool CarryOff::may_start(ControlCom::EControlType move)
{
    return move != ControlCom::eControlJump || !lends_leap();
}

bool CarryOff::lends_leap() const { return body.kind().moves.jump.fly.empty(); }

void CarryOff::send(const CEntityAlive* prey, pcstr held_by, const Fvector& target, float factor)
{
    m_prey = prey ? prey->ID() : ALife::_OBJECT_ID(-1);
    m_held_by = held_by;
    m_target = target;
    m_factor = factor;
    m_sent = true;
    m_to_leap = true;
}

void CarryOff::drag()
{
    CEntityAlive* const prey = smart_cast<CEntityAlive*>(Level().Objects.net_Find(m_prey));
    IKinematics* const kinematics = prey ? smart_cast<IKinematics*>(prey->Visual()) : nullptr;
    if (!kinematics)
        return;

    if (CMonsterSquad* const squad = monster_squad().get_squad(&body))
        squad->hold_corpse(&body, prey);

    CPHMovementControl* const movement = body.character_physics_support()->movement();
    movement->PHCaptureObject(prey, kinematics->LL_BoneID(m_held_by));

    IPHCapture* const capture = movement->PHCapture();
    if (!m_to_leap || !capture || capture->Failed())
        return;

    body.com_man().script_capture(ControlCom::eControlAnimation);
    smart_cast<IKinematicsAnimated*>(body.Visual())->PlayCycle(g_carry_off->seize.c_str(), TRUE, on_seized, this);
    m_to_leap = false;
}

void CarryOff::leap()
{
    if (Veil* const veil = body.part<Veil>())
        veil->order_to_hide();
    body.com_man().script_jump(m_target, m_factor);
    body.sound().play(MonsterSound::eMonsterSoundAggressive);
}

void CarryOff::on_seized(CBlend* blend) { static_cast<CarryOff*>(blend->CallbackParam)->leap(); }
