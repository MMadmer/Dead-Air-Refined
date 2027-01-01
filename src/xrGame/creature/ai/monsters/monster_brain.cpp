// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/monster_brain.h"
#include "creature/ai/monsters/ai_monster_squad.h"
#include "creature/ai/monsters/ai_monster_squad_manager.h"
#include "creature/ai/monsters/brain_rows.h"
#include "creature/ai/monsters/brains.h"
#include "creature/ai/monsters/controlled_entity.h"
#include "creature/ai/monsters/creature_kind.h"
#include "creature/ai/monsters/monster_home.h"
#include "player/Actor.h"
#include "object/EntityCondition.h"
#include "alife/alife_simulator.h"
#include "creature/ai/monsters/ai_monster_defs.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/control_manager_custom.h"
#include "creature/ai/monsters/creature_traits.h"
#include "creature/ai/monsters/monster_corpse_manager.h"
#include "creature/ai/monsters/monster_enemy_manager.h"
#include "creature/ai/monsters/monster_hit_memory.h"
#include "creature/ai/monsters/monster_morale.h"
#include "creature/ai/monsters/pack.h"
#include "creature/mind_events.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "level/da_ai.h"

namespace
{
struct KnownPlan
{
    const BrainKind* kind;
    shared_str own; // the section a monster names, null for none
    std::shared_ptr<const BrainPlan> plan;
};
xr_vector<KnownPlan> known_plans;

// "squad.<name>": a role in the attack of the pack a monster leads.
void read_roles(Skills::Overlay& overlay, Pack::Roles& roles)
{
    const auto add = [&roles](pcstr section, const Skills::Row& row) {
        Pack::Role role;
        xr_string mistake;
        if (Pack::read(row, role, mistake))
            roles.put(std::move(role));
        else
            Msg("! [%s] squad.%s = %s: %s", section, row.name, row.words, mistake.c_str());
    };

    for (const Skills::Row& row : BrainRows::pack)
        add("built in", row);

    constexpr std::string_view choice = "squad.";
    for (Skills::Overlay::Entry& entry : overlay.entries)
    {
        if (!std::string_view(entry.row.name).starts_with(choice))
            continue;
        entry.taken = true;

        const pcstr own = entry.row.name + choice.size();
        if (!xr_strcmp(entry.row.words, "off"))
            roles.remove(own);
        else
            add(entry.section, {own, entry.row.words});
    }
}
} // namespace

void forget_brain_plans() { known_plans.clear(); }

void CMonsterBrain::load(pcstr section)
{
    const shared_str own = READ_IF_EXISTS(pSettings, r_string, section, "brain", nullptr);
    const auto known = std::ranges::find_if(
        known_plans, [this, &own](const KnownPlan& it) { return it.kind == &m_kind && it.own == own; });
    if (known != known_plans.end())
    {
        m_plan = known->plan;
        m_tree.make(*this, m_plan->states);
    }
    else
    {
        m_plan = read_plan(section, own);
        known_plans.push_back({&m_kind, own, m_plan});
    }

    std::span<const Skills::Table> tables(m_plan->tables);
    take_skills(tables);
}

std::shared_ptr<const BrainPlan> CMonsterBrain::read_plan(pcstr section, const shared_str& own)
{
    const auto plan = std::make_shared<BrainPlan>();
    Skills::Overlay overlay;
    const auto take = [&overlay](pcstr from) {
        for (const CInifile::Item& item : pSettings->r_section(from).Data)
            overlay.entries.push_back({from, {item.first.c_str(), item.second.empty() ? "" : item.second.c_str()}});
    };

    string128 species;
    xr_sprintf(species, "brain_%s", m_kind.name);
    if (pSettings->section_exist(species))
        take(species);
    if (own)
    {
        if (pSettings->section_exist(own))
            take(own.c_str());
        else
            Msg("! [%s] brain = %s: there is no such section", section, own.c_str());
    }

    read_roles(overlay, plan->roles);

    // A skill of a config brings a common state the species has none of.
    const std::span<const StateNode> states = m_kind.tree();
    xr_vector<StateNode>& nodes = plan->states;
    nodes.assign(states.begin(), states.end());
    for (const Skills::Overlay::Entry& entry : overlay.entries)
    {
        Skills::Skill skill;
        xr_string mistake;
        if (strchr(entry.row.name, '.') || !Skills::read(entry.row, skill, mistake))
            continue;
        const std::span<const StateNode> common = Brains::common_states();
        const auto state = std::ranges::find(common, skill.state, &StateNode::id);
        if (state != common.end() && std::ranges::find(nodes, skill.state, &StateNode::id) == nodes.end())
            nodes.push_back(*state);
    }

    m_tree.make(*this, nodes);
    read_skills(overlay, plan->tables);

    for (const Skills::Overlay::Entry& entry : overlay.entries)
        if (!entry.taken)
            Msg("! [%s] %s: a %s makes no such choice", entry.section, entry.row.name, m_kind.name);
    return plan;
}

void CMonsterBrain::update()
{
    if (!::detail::object_exists_in_alife_registry(object->ID()) || !object->g_Alive())
        return;
    execute();
    tell_changes();
}

void CMonsterBrain::tell_changes()
{
    const CEntityAlive* const enemy = object->EnemyMan.get_enemy();
    const u16 enemy_id = enemy ? enemy->ID() : u16(-1);
    if (const u16 before = std::exchange(m_told_enemy, enemy_id); before != enemy_id)
        MindEvents::mutant_enemy(*object, enemy_id, before);
    if (m_skill && std::exchange(m_told_skill, m_skill) != m_skill)
        MindEvents::mutant_skill(*object, m_skill->name);
}

void CMonsterBrain::execute_script_state()
{
    if (CState* state = get_state_current())
        state->execute();
}

void CMonsterBrain::entered()
{
    if (current_substate == eStateAttack)
        object->com_man().attack_begins();
}

bool CMonsterBrain::holds(const Skills::Condition& condition)
{
    using Skills::Word;

    const auto told = [this](ESquadCommandType type, const shared_str& role = nullptr) {
        const CMonsterSquad* const squad = monster_squad().get_squad(object);
        const SSquadCommand* const command = squad ? &squad->GetCommand(object) : nullptr;
        return command && command->is(type) && command->role == role;
    };

    const CEntityAlive* const enemy = object->EnemyMan.get_enemy();
    const float value = condition.value;
    const u32 now = Device.dwTimeGlobal;
    switch (condition.word)
    {
    case Word::controlled: return object->m_controlled && object->m_controlled->is_under_control();
    case Word::enemy: return enemy;
    case Word::engaged: return object->engages_enemy();
    case Word::enemy_is_actor: return enemy && smart_cast<const CActor*>(enemy);
    case Word::enemy_unseen: return object->EnemyMan.get_enemy_time_last_seen() + u32(value) < now;
    case Word::enemy_nearer:
        return enemy && object->Position().distance_to(object->EnemyMan.known_position()) < value;
    case Word::afraid: return object->EnemyMan.get_danger_type() == eStrong;
    case Word::hit: return object->HitMemory.is_hit();
    case Word::hit_within:
        return object->HitMemory.is_hit() && object->HitMemory.get_last_hit_time() + u32(value) > now;
    case Word::hears_interesting: return object->hear_interesting_sound;
    case Word::hears_dangerous: return object->hear_dangerous_sound;
    case Word::sound_nearer:
        return object->SoundMemory.IsRememberSound() &&
            object->Position().distance_to(object->SoundMemory.GetSound().position) < value;
    case Word::corpse: return object->CorpseMan.get_corpse();
    case Word::despondent: return object->Morale.is_despondent();
    case Word::health_below: return object->conditions().GetHealth() < value;
    case Word::at_home: return object->Home->at_home();
    case Word::attacks_on_move: return object->can_attack_on_move();
    case Word::runs_attack: return object->kind().traits.charges;
    case Word::rest_ordered: return told(SC_REST);
    case Word::follow_ordered: return told(SC_FOLLOW);
    case Word::role: return told(SC_ATTACK, condition.name);
    case Word::flag: return m_flags.raised(condition.name);
    case Word::chance: return Random.randF() < value;
    case Word::hour: return condition.hours.holds(float(Level().GetGameDayTimeMS()) / 3600000.f);
    case Word::social: return DaAi::feature(DaAi::Feature::social);
    case Word::busy: return object->com_man().ta_is_active();
    // What only one species or one choice knows.
    default: return false;
    }
}
