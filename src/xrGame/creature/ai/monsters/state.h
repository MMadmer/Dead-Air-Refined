// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "creature/ai/monsters/skills.h"
#include "creature/ai/monsters/state_defs.h"
#include "creature/ai/monsters/state_tree.h"
#include "creature/ai/monsters/states/state_data.h"
#include "creature/ai/monsters/control_com_defs.h"
#include "creature/ai/monsters/ai_monster_defs.h"

#ifdef DEBUG
#include "base/debug_text_tree.h"
#endif

class CBaseMonster;

inline TTime xr_current_time() { return Device.dwTimeGlobal; }

// One thing a monster does, or a choice between several: what a monster can do is a tree of such states.
class CState
{
public:
    explicit CState(CBaseMonster* obj) : object(obj) {}
    virtual ~CState() = default;
    CState(const CState&) = delete;
    CState& operator=(const CState&) = delete;

    // The states below this one. A class without a list of its own takes the list of its base.
    static std::span<const StateNode> tree() { return {}; }

    virtual void reinit();
    // What the choices of the tree choose between (skills.h), the rows of a config over their own: a table for each choice,
    // behind those of the choices below it.
    virtual void read_skills(Skills::Overlay& overlay, xr_vector<Skills::Table>& tables) const;
    // Takes the tables of its choices off the front, once, before the state is first used.
    virtual void take_skills(std::span<const Skills::Table>& tables);

    virtual void initialize();
    virtual void execute();
    virtual void finalize();
    virtual void critical_finalize();

    virtual void reset();

    virtual bool check_completion() { return false; }
    virtual bool check_start_conditions() { return true; }
    virtual void reselect_state() {}
    virtual void check_force_state() {}
    virtual bool check_control_start_conditions(ControlCom::EControlType type);

    // What the state above says before this one begins.
    virtual void configure(const StateParams&) {}

    bool has_state(u32 state_id) const { return find_state(state_id); }
    CState* get_state(u32 state_id) const;
    CState* get_state_current() const;
    EMonsterState get_state_type() const;

    TTime time_started() const { return time_state_started; }

#ifdef DEBUG
    void add_debug_info(debug::text_tree& root_s) const;
#endif

protected:
    void select_state(u32 new_state_id);
    virtual void setup_substates() {}

    u32 current_substate{u32(-1)};
    u32 prev_substate{u32(-1)};
    TTime time_state_started{};

    CBaseMonster* const object;

private:
    friend class StateTree;
    std::span<const StateChild> m_children;

    CState* find_state(u32 state_id) const;
};
