#include "StdAfx.h"
#include "ai/monsters/snork/snork.h"
#include "snork_brain.h"
#include "detail_path_manager_space.h"
#include "detail_path_manager.h"
#include "Level.h"
#include "ai/monsters/monster_velocity_space.h"
#include "sound_player.h"
#include "ai/monsters/control_animation_base.h"
#include "ai/monsters/control_movement_base.h"
#include "PHMovementControl.h"
#ifdef _DEBUG
#include "Actor.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "level_debug.h"
#include "cover_point.h"
#include "ai/monsters/monster_cover_manager.h"
#endif

CSnork::CSnork()
{
    Brain.reset(xr_new<CSnorkBrain>(this));
    com_man().add_ability(ControlCom::eControlJump);
    com_man().add_ability(ControlCom::eControlThreaten);
}

CSnork::~CSnork() = default;
void CSnork::Load(LPCSTR section)
{
    inherited::Load(section);

    PostLoad(section);
}

void CSnork::reinit()
{
    inherited::reinit();

    move().load_velocity(cNameSect().c_str(), "Velocity_JumpGround", MonsterMovement::eSnorkVelocityParameterJumpGround);
    com_man().load_jump_data("stand_attack_2_0", nullptr, "stand_attack_2_1", "stand_somersault_0", u32(-1),
        MonsterMovement::eSnorkVelocityParameterJumpGround, 0);

    start_threaten = false;
    com_man().set_threaten_data("stand_threaten_0", 0.63f);
}

void CSnork::UpdateCL()
{
    inherited::UpdateCL();

//////////////////////////////////////////////////////////////////////////

// find_geometry	();
//////////////////////////////////////////////////////////////////////////

#ifdef _DEBUG
    // test
    IGameObject* obj = Level().CurrentEntity();
    if (!obj)
        return;
    const CCoverPoint* point = CoverMan->find_cover(obj->Position(), 10.f, 30.f);

    DBG().level_info(this).clear();
    if (point)
    {
        DBG().level_info(this).add_item(point->position(), COLOR_RED);

        Fvector pos;
        pos.set(Position());
        pos.y += 5.f;

        DBG().level_info(this).add_item(Position(), pos, COLOR_GREEN);
    }
#endif
}

#define TRACE_RANGE 30.f

float CSnork::trace(const Fvector& dir)
{
    float ret_val = flt_max;

    collide::rq_result l_rq;

    Fvector trace_from;
    Center(trace_from);

    float trace_dist = Radius() + TRACE_RANGE;

    if (Level().ObjectSpace.RayPick(trace_from, dir, trace_dist, collide::rqtStatic, l_rq, this))
    {
        if ((l_rq.range < trace_dist))
            ret_val = l_rq.range;
    }

    return ret_val;
}

#define JUMP_DISTANCE 10.f
bool CSnork::find_geometry(Fvector& dir)
{
    // 1. trace direction
    dir = Direction();
    float range;

    if (trace_geometry(dir, range))
    {
        if (range < JUMP_DISTANCE)
        {
            return true;
        }
    }

    return false;
}

bool CSnork::trace_geometry(const Fvector& d, float& range)
{
    Fvector dir;
    float h, p;

    Fvector Pl, Pc, Pr;
    Fvector center;
    Center(center);

    range = trace(d);
    if (range > TRACE_RANGE)
        return false;

    float angle = asin(1.f / range);

    // trace center ray
    dir = d;

    dir.getHP(h, p);
    p += angle;
    dir.setHP(h, p);
    dir.normalize_safe();

    range = trace(dir);
    if (range > TRACE_RANGE)
        return false;

    Pc.mad(center, dir, range);

    // trace left ray
    Fvector temp_p;
    temp_p.mad(Pc, XFORM().i, Radius() / 2);
    dir.sub(temp_p, center);
    dir.normalize_safe();

    range = trace(dir);
    if (range > TRACE_RANGE)
        return false;

    Pl.mad(center, dir, range);

    // trace right ray
    Fvector inv = XFORM().i;
    inv.invert();
    temp_p.mad(Pc, inv, Radius() / 2);
    dir.sub(temp_p, center);
    dir.normalize_safe();

    range = trace(dir);
    if (range > TRACE_RANGE)
        return false;

    Pr.mad(center, dir, range);

    float h1, p1, h2, p2;

    Fvector().sub(Pl, Pc).getHP(h1, p1);
    Fvector().sub(Pc, Pr).getHP(h2, p2);

    return (fsimilar(h1, h2, 0.1f) && fsimilar(p1, p2, 0.1f));
}

void CSnork::CheckSpecParams(u32 spec_params)
{
    if ((spec_params & ASP_CHECK_CORPSE) == ASP_CHECK_CORPSE)
    {
        com_man().seq_run(anim().get_motion_id(eAnimCheckCorpse));
    }

    if ((spec_params & ASP_STAND_SCARED) == ASP_STAND_SCARED)
    {
        anim().SetCurAnim(eAnimLookAround);
        return;
    }
}

void CSnork::HitEntityInJump(const CEntity* pEntity)
{
    SAAParam& params = anim().AA_GetParams("stand_attack_2_1");
    HitEntity(pEntity, params.hit_power, params.impulse, params.impulse_dir);
}

//////////////////////////////////////////////////////////////////////////
void CSnork::jump(const Fvector& position, float factor)
{
    com_man().script_jump(position, factor);
    sound().play(MonsterSound::eMonsterSoundAggressive);
}

bool CSnork::check_start_conditions(ControlCom::EControlType type)
{
    if (!inherited::check_start_conditions(type))
        return false;

    if (type == ControlCom::eControlThreaten)
    {
        if (!start_threaten)
            return false;
        start_threaten = false;
        if (Random.randI(100) < 50)
            return false;
    }

    return true;
}

void CSnork::on_activate_control(ControlCom::EControlType type)
{
    if (type == ControlCom::eControlThreaten)
    {
        sound().play(MonsterSound::eMonsterSoundThreaten);
    }
}
