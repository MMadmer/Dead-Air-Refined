#include "StdAfx.h"
#include "creature/ai/monsters/control_animation_base.h"
#include "creature/ai/monsters/control_direction_base.h"
#include "creature/ai/monsters/control_movement_base.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "creature/detail_path_manager.h"
#include "base/ai/monsters/monster_velocity_space.h"
#include "creature/flight.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "Common/world/BodyFrame.h"
#include "object/creature_drive.h"
#include "creature/CustomMonster.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "creature/movement_manager.h"
#include "xrCore/Tuning.h"
#include "xrNav/Path.h"

#include <bit>
#include <utility>

namespace
{
// configs\engine\beast_gait.ltx
struct Moments
{
    float struck_at;
    u32 hurt_again; // ms

    void Read(const Tuning::Section& in)
    {
        in(struck_at, "struck_at");
        in(hurt_again, "hurt_again");
    }
};
const Tuning::Table<Moments> g_moments{"engine_beast_motion"};
} // namespace

CControlAnimationBase::CControlAnimationBase()
{
    m_override_animation = eAnimUndefined;
    m_override_animation_index = (u32)-1;

    init_anim_storage();
}

CControlAnimationBase::~CControlAnimationBase() { free_anim_storage(); }
void CControlAnimationBase::reinit()
{
    inherited::reinit();

    m_tAction = ACT_STAND_IDLE;
    spec_params = 0;

    fx_time_last_play = 0;

    accel_init();

    // обновить количество анимаций
    UpdateAnimCount();
    take_model();

    m_body = {};
    m_asked = eAnimStandIdle;
    m_held = 0.f;
    m_held_back = false;
    m_turns_first = false;
    m_turns_for = 0.f;
    m_turns_running = false;
    m_strikes = every_strike;
    m_strike_waits = 0.f;
    m_strike_over = false;
    m_round = {};
    m_round_moment = 0.f;

    // инициализация информации о текущей анимации
    m_cur_anim.set_motion(eAnimStandIdle);
    m_cur_anim.index = 0;
    m_cur_anim.time_started = 0;
    m_cur_anim.speed._set_current(-1.f);
    m_cur_anim.speed._set_target(-1.f);
    m_cur_anim.speed_change_vel = 1.f;

    prev_motion = cur_anim_info().get_motion();

    m_prev_character_velocity = 0.01f;

    spec_anim = eAnimUndefined;

    // test
    m_man->capture(this, ControlCom::eControlAnimation);
    m_man->subscribe(this, ControlCom::eventAnimationSignal);

    AA_reload(pSettings->r_string(m_object->cNameSect().c_str(), "attack_params"));

    braking_mode = false;

    m_state_attack = false;
    m_override_animation = eAnimUndefined;
    m_override_animation_index = (u32)-1;
}

void CControlAnimationBase::on_start_control(ControlCom::EControlType type)
{
    if (type == ControlCom::eControlAnimation)
    {
        m_man->subscribe(this, ControlCom::eventAnimationEnd);
        m_state_attack = false;
        m_strike_over = false;
        select_animation();
    }
}

void CControlAnimationBase::on_stop_control(ControlCom::EControlType type)
{
    if (type == ControlCom::eControlAnimation)
    {
        m_man->unsubscribe(this, ControlCom::eventAnimationEnd);
        m_state_attack = false;
    }
}

void CControlAnimationBase::on_event(ControlCom::EEventType type, ControlCom::IEventData* data)
{
    if (type == ControlCom::eventAnimationEnd)
    {
        // What follows a strike is chosen anew, in this frame: the enemy may stand elsewhere, or the mind has changed.
        if (std::exchange(m_state_attack, false))
            m_strike_over = true;
        else
            select_animation(true);
    }
    else if (type == ControlCom::eventAnimationSignal)
    {
        auto event_data = (SAnimationSignalEventData*)data;
        if (event_data->event_id == CControlAnimation::eAnimationHit)
            check_hit(event_data->motion, event_data->time_perc);
    }
}

float CControlAnimationBase::get_animation_length(EMotionAnim anim, u32 index) const
{
    MotionID motion;
    float length;
    bool res = get_animation_info(anim, index, motion, length);
    R_ASSERT(res);
    return length;
}

bool CControlAnimationBase::get_animation_info(EMotionAnim anim, u32 index, MotionID& motion, float& length) const
{
    SAnimItem* anim_it = m_anim_storage[anim];
    if (!anim_it)
    {
        return false;
    }

    string256 animation_name;
    xr_sprintf(animation_name, "%s%u", anim_it->target_name.c_str(), index);

    IKinematicsAnimated* animated = smart_cast<IKinematicsAnimated*>(m_object->Visual());
    if (!animated)
    {
        return false;
    }

    motion = animated->ID_Cycle_Safe(animation_name);

    length = animated->get_animation_length(motion);
    return true;
}

float CControlAnimationBase::get_animation_hit_time(EMotionAnim anim, u32 index) const
{
    float animation_time;
    MotionID motion;
    bool res = get_animation_info(anim, index, motion, animation_time);
    VERIFY(res);
    if (!res)
    {
        return g_moments->struck_at;
    }

    // When the clip shows the strike, which is not always when the table tells it.
    if (const std::optional<float> share = m_man->animation().strikes().strikes_at(motion))
        return *share * animation_time;

    VERIFY(false);
    return g_moments->struck_at;
}

u32 CControlAnimationBase::get_animation_variants_count(EMotionAnim anim) const
{
    SAnimItem* anim_it = m_anim_storage[anim];
    VERIFY(anim_it);
    return anim_it->count;
}

void CControlAnimationBase::select_animation(bool anim_end)
{
    if (m_visual != m_object->Visual())
        take_model();

    // start new animation
    SControlAnimationData* ctrl_data = (SControlAnimationData*)m_man->data(this, ControlCom::eControlAnimation);
    if (!ctrl_data)
        return;

    if (m_state_attack && !anim_end)
        return;

    // получить элемент SAnimItem, соответствующий текущей анимации
    const EMotionAnim place = cur_anim_info().get_motion();
    SAnimItem* anim_it = m_anim_storage[place];
    VERIFY(anim_it);

    // определить необходимый индекс
    int index;

    if (m_override_animation == place && m_override_animation_index != (u32)-1)
    {
        VERIFY(anim_it->count != 0);
        VERIFY(m_override_animation_index < anim_it->count);
        index = m_override_animation_index;
    }
    else if (anim_it->spec_id != -1)
    {
        index = anim_it->spec_id;
    }
    else
    {
        VERIFY(anim_it->count != 0);
        const u32 there = anim_it->count < 32 ? (u32(1) << anim_it->count) - 1 : every_strike;
        if (u32 fit = place == eAnimAttack && m_strikes != every_strike ? m_strikes & there : 0)
        {
            // One of those that reach.
            for (int skipped = ::Random.randI(std::popcount(fit)); skipped > 0; --skipped)
                fit &= fit - 1;
            index = std::countr_zero(fit);
        }
        else
            index = ::Random.randI(anim_it->count);
    }

    // установить анимацию
    string128 s1, s2;
    MotionID cur_anim =
        m_model->ID_Cycle_Safe(strconcat(sizeof(s2), s2, anim_it->target_name.c_str(), xr_itoa(index, s1, 10)));
    if (!cur_anim.valid())
        FATAL(s2);

    CMotionDef* const def = m_model->LL_GetMotionDef(cur_anim);
    m_state_attack = place == eAnimAttack && ((def && def->StopAtEnd()) || strikes(cur_anim));

    // Setup Com
    const BlendRef shown = ctrl_data->global.blend;
    const CBlend* const plays = shown.get();
    const gait::Gait* const measured = has_override_animation() ? nullptr : gait_of(cur_anim);
    // What goes round already is not begun anew.
    const bool goes_on = measured && plays && plays->motionID == cur_anim && plays->playing && !plays->stop_at_end &&
        plays->blend_state() == CBlend::eAccrue && !strikes(cur_anim);
    ctrl_data->global.set_motion(cur_anim);
    ctrl_data->global.actual = goes_on;
    if (!goes_on)
    {
        if (measured)
            ctrl_data->global.start = start_of(shown, cur_anim);
        if (measured && measured->goes() && !IsStandCurAnim())
        {
            const float authored = def->Speed();
            ctrl_data->set_speed(authored * gait::pace(m_body.velocity.magnitude(), measured->speed() * authored).rate);
        }
        else
            ctrl_data->set_speed(m_cur_anim.speed._get_target());
    }

    // Заполнить текущую анимацию
    string64 st, tmp;
    strconcat(sizeof(st), st, anim_it->target_name.c_str(), xr_itoa(index, tmp, 10));
    m_cur_anim.name = st;
    m_cur_anim.index = u8(index);
    m_cur_anim.time_started = Device.dwTimeGlobal;
    m_cur_anim.speed._set_current(1.f);
    m_cur_anim.speed._set_target(-1.f);
}

// проверить существует ли переход из анимации from в to
bool CControlAnimationBase::CheckTransition(EMotionAnim from, EMotionAnim to)
{
    if (!m_man->check_start_conditions(ControlCom::eControlSequencer))
        return false;

    // поиск соответствующего перехода
    bool b_activated = false;
    EMotionAnim cur_from = from;
    EPState state_from = GetState(cur_from);
    EPState state_to = GetState(to);

    const std::span<const MotionSet::Pass> passes = m_set->passes();
    for (auto pass = passes.begin(); pass != passes.end();)
    {
        if (!has(pass->by) || !pass->from.fits(cur_from, state_from) || !pass->to.fits(to, state_to))
        {
            ++pass;
            continue;
        }

        // переход годится
        if (!b_activated)
        {
            m_object->com_man().seq_init();
        }

        m_object->com_man().seq_add(get_motion_id(pass->by));
        b_activated = true;
        if (!pass->chain)
            break;

        cur_from = pass->by;
        state_from = GetState(cur_from);
        pass = passes.begin(); // начать сначала
    }

    if (b_activated)
    {
        m_object->com_man().seq_switch();
        return true;
    }

    return false;
}

void CControlAnimationBase::CheckReplacedAnim()
{
    for (const MotionSet::Replacement& replacement : m_set->replacements())
    {
        if (cur_anim_info().get_motion() == replacement.from && has(replacement.to) && replaces(replacement.when))
        {
            cur_anim_info().set_motion(replacement.to);
            return;
        }
    }
}

bool CControlAnimationBase::replaces(MotionSet::When when) const
{
    const CreatureDrive& drive = m_object->drive();
    const CFlight* const flight = drive.flight();
    switch (when)
    {
    case MotionSet::When::Swoops: return flight && flight->attacks();
    case MotionSet::When::Sits: return flight && flight->sits();
    case MotionSet::When::Glides: return flight && flight->glides();
    case MotionSet::When::Flies: return flight && !flight->sits();
    case MotionSet::When::Falls: return drive.finds_own_way() && drive.frame().support == SupportKind::None;
    case MotionSet::When::Climbs: return drive.frame().support == SupportKind::Surface;
    case MotionSet::When::Damaged: return m_object->m_bDamaged;
    case MotionSet::When::TurnsLeft: return m_object->m_bRunTurnLeft;
    case MotionSet::When::TurnsRight: return m_object->m_bRunTurnRight;
    }
    NODEFAULT;
}

// Who has no motion for the action stands.
EMotionAnim CControlAnimationBase::motion_of(EAction action) const
{
    const EMotionAnim motion = m_set->of(action);
    return has(motion) ? motion : eAnimStandIdle;
}

SAAParam& CControlAnimationBase::AA_GetParams(LPCSTR anim_name)
{
    // искать текущую анимацию в AA_VECTOR
    MotionID motion = smart_cast<IKinematicsAnimated*>(m_object->Visual())->LL_MotionID(anim_name);

    for (auto it = m_attack_anims.begin(); it != m_attack_anims.end(); ++it)
    {
        if (it->motion == motion)
            return (*it);
    }

    VERIFY3(FALSE, "Error! No animation in AA_VECTOR! Animation = ", anim_name);
    return (*(m_attack_anims.begin()));
}

SAAParam& CControlAnimationBase::AA_GetParams(MotionID motion, float time_perc)
{
    // искать текущую анимацию в AA_VECTOR
    for (auto it = m_attack_anims.begin(); it != m_attack_anims.end(); ++it)
    {
        if ((it->motion == motion) && (it->time == time_perc))
            return (*it);
    }

    VERIFY2(FALSE, "Error! No animation in AA_VECTOR! Animation = [UNKNOWN]");
    return (*(m_attack_anims.begin()));
}

EPState CControlAnimationBase::GetState(EMotionAnim a)
{
    // найти анимацию
    SAnimItem* item_it = m_anim_storage[a];
    VERIFY2(item_it, make_string("animation not found in m_anim_storage!"));

    return item_it->pos_state;
}

void CControlAnimationBase::FX_Play(EHitSide side, float amount)
{
    if (fx_time_last_play + g_moments->hurt_again > m_object->m_dwCurrentTime)
        return;

    const SAnimItem* anim_it = m_anim_storage[cur_anim_info().get_motion()];
    VERIFY(anim_it);

    clamp(amount, 0.f, 1.f);

    pcstr fx{};
    switch (side)
    {
    case eSideFront: fx = anim_it->fxs.front.c_str(); break;
    case eSideBack:  fx = anim_it->fxs.back.c_str();  break;
    case eSideLeft:  fx = anim_it->fxs.left.c_str();  break;
    case eSideRight: fx = anim_it->fxs.right.c_str(); break;
    default: break;
    }

    if (fx && fx[0])
    {
        smart_cast<IKinematicsAnimated*>(m_object->Visual())->PlayFX(fx, amount);
    }

    fx_time_last_play = m_object->m_dwCurrentTime;
}

float CControlAnimationBase::GetAnimSpeed(EMotionAnim anim)
{
    SAnimItem* anim_it = m_anim_storage[anim];
    VERIFY(anim_it);

    CMotionDef* def = get_motion_def(anim_it, 0);

    // The cycle may be absent from the current visual; a neutral speed keeps the AI running.
    if (!def)
        return 1.f;

    return (def->Dequantize(def->speed));
}

bool CControlAnimationBase::IsStandCurAnim()
{
    SAnimItem* item_it = m_anim_storage[cur_anim_info().get_motion()];
    VERIFY2(item_it, make_string("animation not found in m_anim_storage!"));
    ;

    if (fis_zero(item_it->velocity.velocity.linear))
        return true;
    return false;
}

EAction CControlAnimationBase::VelocityIndex2Action(u32 velocity_index)
{
    switch (velocity_index)
    {
    case MonsterMovement::eVelocityParameterStand: return ACT_STAND_IDLE;
    case MonsterMovement::eVelocityParameterWalkNormal: return ACT_WALK_FWD;
    case MonsterMovement::eVelocityParameterRunNormal: return ACT_RUN;
    case MonsterMovement::eVelocityParameterWalkDamaged: return ACT_WALK_FWD;
    case MonsterMovement::eVelocityParameterRunDamaged: return ACT_RUN;
    case MonsterMovement::eVelocityParameterSteal: return ACT_STEAL;
    case MonsterMovement::eVelocityParameterDrag: return ACT_DRAG;
    case MonsterMovement::eVelocityParameterWalkSmelling: return ACT_HOME_WALK_SMELLING;
    case MonsterMovement::eVelocityParameterWalkGrowl:
        return ACT_HOME_WALK_GROWL;
    case MonsterMovement::eVelocityParameterInvisible: return ACT_RUN;
    }

    return m_object->CustomVelocityIndex2Action(velocity_index);
}

///////////////////////////////////////////////////////////////////////////////////////
void CControlAnimationBase::UpdateAnimCount()
{
    IKinematicsAnimated* skel = smart_cast<IKinematicsAnimated*>(m_object->Visual());
    xr_vector<size_t> subjectsToDelete;

    for (auto it = m_anim_storage.begin(); it != m_anim_storage.end(); ++it)
    {
        if (!(*it))
            continue;

        // проверить, были ли уже загружены данные
        if ((*it)->count != 0)
            return;

        string128 s, s_temp;
        u8 count = 0;

        for (int i = 0;; ++i)
        {
            strconcat(sizeof(s_temp), s_temp, (*it)->target_name.c_str(), xr_itoa(i, s, 10));
            LPCSTR name = s_temp;
            MotionID id = skel->ID_Cycle_Safe(name);

            if (id.valid())
            {
                count++;
            }
            else
                break;
        }

        if (count != 0)
            (*it)->count = count;
        else
        {
            xr_sprintf(s, "Error! No animation: %s for monster %s", (*it)->target_name.c_str(), m_object->cName().c_str());
            Msg("! %s", s);
            VERIFY2(count != 0, s);
            subjectsToDelete.emplace_back(std::distance(m_anim_storage.begin(), it));
        }
    }

    for (size_t idx : subjectsToDelete)
        xr_delete(m_anim_storage[idx]);
}

void CControlAnimationBase::SetCurAnim(EMotionAnim a) { cur_anim_info().set_motion(a); }

CMotionDef* CControlAnimationBase::get_motion_def(SAnimItem* it, u32 index) const
{
    string128 s1, s2;
    IKinematicsAnimated* skeleton_animated = smart_cast<IKinematicsAnimated*>(m_object->Visual());
    const MotionID& motion_id =
        skeleton_animated->ID_Cycle_Safe(strconcat(sizeof(s2), s2, it->target_name.c_str(), xr_itoa(index, s1, 10)));
    return (skeleton_animated->LL_GetMotionDef(motion_id));
}

MotionID CControlAnimationBase::get_motion_id(EMotionAnim a, u32 index) const
{
    // получить элемент SAnimItem, соответствующий текущей анимации
    SAnimItem* anim_it = m_anim_storage[a];
    VERIFY(anim_it);

    // определить необходимый индекс
    if (index == u32(-1))
    {
        if (-1 != anim_it->spec_id)
            index = anim_it->spec_id;
        else
        {
            VERIFY(anim_it->count != 0);
            index = ::Random.randI(anim_it->count);
        }
    }

    string128 s1, s2;
    return (smart_cast<IKinematicsAnimated*>(m_object->Visual())
                ->ID_Cycle_Safe(strconcat(sizeof(s2), s2, anim_it->target_name.c_str(), xr_itoa(index, s1, 10))));
}

// Along its way it slows down as it can; off it there is nowhere to go on to.
void CControlAnimationBase::stop_now()
{
    if (goes_its_way() && !m_man->path_builder().waits())
        m_object->move().stop_accel();
    else
        m_object->move().stop();
}

void parse_anim_params(LPCSTR val, SAAParam& anim)
{
    string16 cur_elem;

    _GetItem(val, 0, cur_elem);
    anim.time = float(atof(cur_elem));
    _GetItem(val, 1, cur_elem);
    anim.hit_power = float(atof(cur_elem));
    _GetItem(val, 2, cur_elem);
    anim.impulse = float(atof(cur_elem));
    _GetItem(val, 3, cur_elem);
    anim.impulse_dir.x = float(atof(cur_elem));
    _GetItem(val, 4, cur_elem);
    anim.impulse_dir.y = float(atof(cur_elem));
    _GetItem(val, 5, cur_elem);
    anim.impulse_dir.z = float(atof(cur_elem));
    _GetItem(val, 6, cur_elem);
    anim.foh.from_yaw = float(atof(cur_elem));
    _GetItem(val, 7, cur_elem);
    anim.foh.to_yaw = float(atof(cur_elem));
    _GetItem(val, 8, cur_elem);
    anim.foh.from_pitch = float(atof(cur_elem));
    _GetItem(val, 9, cur_elem);
    anim.foh.to_pitch = float(atof(cur_elem));
    _GetItem(val, 10, cur_elem);
    anim.dist = float(atof(cur_elem));

    anim.impulse_dir.normalize();

    float clamp_val = PI_DIV_2 - EPS_L;
    clamp(anim.foh.from_yaw, -clamp_val, clamp_val);
    clamp(anim.foh.to_yaw, -clamp_val, clamp_val);
    clamp(anim.foh.from_pitch, -clamp_val, clamp_val);
    clamp(anim.foh.to_pitch, -clamp_val, clamp_val);
}

void CControlAnimationBase::AA_reload(LPCSTR section)
{
    if (!pSettings->section_exist(section))
        return;

    m_attack_anims.clear();

    SAAParam anim;
    LPCSTR anim_name, val;

    IKinematicsAnimated* skel_animated = smart_cast<IKinematicsAnimated*>(m_object->Visual());

    for (u32 i = 0; pSettings->r_line(section, i, &anim_name, &val); ++i)
    {
        anim.motion = skel_animated->LL_MotionID(anim_name);
        if (!anim.motion.valid())
            continue;

        // check if it is compound (if there is one item, mean it as a section)
        if (_GetItemCount(val) == 1)
        {
            LPCSTR compound_section = val;
            LPCSTR unused_line_name;

            for (u32 k = 0; pSettings->r_line(compound_section, k, &unused_line_name, &val); ++k)
            {
                parse_anim_params(val, anim);

                m_attack_anims.push_back(anim);
                m_man->animation().add_anim_event(anim.motion, anim.time, CControlAnimation::eAnimationHit);
            }
        }
        else
        {
            parse_anim_params(val, anim);

            m_attack_anims.push_back(anim);
            m_man->animation().add_anim_event(anim.motion, anim.time, CControlAnimation::eAnimationHit);
        }
    }
}

void CControlAnimationBase::init_anim_storage()
{
    m_anim_storage.reserve(eAnimCount);
    for (u32 i = 0; i < eAnimCount; i++)
        m_anim_storage.push_back((SAnimItem*)nullptr);
}

void CControlAnimationBase::free_anim_storage()
{
    for (u32 i = 0; i < eAnimCount; i++)
    {
        SAnimItem* item = m_anim_storage[i];
        if (item)
        {
            xr_delete(item);
            m_anim_storage[i] = 0;
        }
    }
}
