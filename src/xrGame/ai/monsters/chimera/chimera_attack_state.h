#pragma once

#include "ai/monsters/state.h"
#include "ai/monsters/ai_monster_defs.h"
#include "ai/monsters/control_com_defs.h"
#include "xrEngine/Feel_Touch.h"

class CBaseMonster;
class CControl_Com;

struct ChimeraAttackDef
{
    float attack_radius;
    TTime prepare_jump_timeout;
    TTime attack_jump_timeout;
    TTime stealth_timeout;
    u32 num_attack_jumps;
    u32 num_prepare_jumps;

    ChimeraAttackDef(const CInifile& ini, const shared_str& section);
};

class ChimeraAttackState : public CState
{
    using inherited = CState;

    const ChimeraAttackDef& m_def;

public:
    explicit ChimeraAttackState(CBaseMonster* monster);
    void initialize() override;
    void execute() override;
    void finalize() override;
    void critical_finalize() override;

private:
    bool check_control_start_conditions(ControlCom::EControlType type) override;
    bool select_target_for_move();

    Fvector correct_jump_pos(Fvector const& pos);
    enum enum_action
    {
        action_jump,
        action_attack
    };
    bool select_target_for_jump(enum_action action);
    bool select_target_for_attack_jump();

    bool check_if_jump_possible(Fvector const& target);
    bool jump(Fvector const& target, bool attack_jump);

    void set_turn_animation();

    float calculate_min_run_distance() const;

    CControl_Com* m_capturer{};

    enum enum_run_side
    {
        run_side_undefined,
        run_side_left,
        run_side_right,
    };
    enum_run_side m_run_side{};
    TTime m_run_side_select_tick{};

    enum enum_state
    {
        state_undefined,
        state_rotate,
        state_prepare_jump
    };
    enum_state m_state{};
    TTime m_state_end_tick{};

    u32 m_num_attack_jumps{};
    u32 m_num_prepare_jumps{};

    TTime m_last_jump_time{};
    TTime m_stealth_end_tick{};

    Fvector m_target{};
    u32 m_target_vertex{};
    Fvector m_jump_target{};

    bool m_allow_jump{};

    bool m_attack_jump{};

    float m_min_run_distance{};
};
