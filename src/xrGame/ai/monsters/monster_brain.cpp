// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/monster_brain.h"
#include "ai/monsters/ai_monster_squad.h"
#include "ai/monsters/ai_monster_squad_manager.h"
#include "ai/monsters/brains.h"
#include "ai/monsters/controlled_entity.h"
#include "ai/monsters/monster_home.h"
#include "ai/monsters/state_monster.h"
#include "Actor.h"
#include "EntityCondition.h"
#include "alife_simulator.h"

#include <algorithm>

void CMonsterBrain::load(pcstr section)
{
    Skills::Overlay overlay;
    const auto take = [&overlay](pcstr from) {
        for (const CInifile::Item& item : pSettings->r_section(from).Data)
            overlay.entries.push_back({from, {item.first.c_str(), item.second.empty() ? "" : item.second.c_str()}});
    };

    string128 species;
    xr_sprintf(species, "brain_%s", m_kind.name);
    if (pSettings->section_exist(species))
        take(species);
    if (pSettings->line_exist(section, "brain"))
    {
        const pcstr own = pSettings->r_string(section, "brain");
        if (pSettings->section_exist(own))
            take(own);
        else
            Msg("! [%s] brain = %s: there is no such section", section, own);
    }

    // A skill of a config brings a common state the species has none of.
    const std::span<const StateNode> own = m_kind.tree();
    xr_vector<StateNode> nodes(own.begin(), own.end());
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
    inherited::load(overlay);

    for (const Skills::Overlay::Entry& entry : overlay.entries)
        if (!entry.taken)
            Msg("! [%s] %s: a %s makes no such choice", entry.section, entry.row.name, m_kind.name);
}

void CMonsterBrain::update()
{
    if (::detail::object_exists_in_alife_registry(object->ID()) && object->g_Alive())
        execute();
}

void CMonsterBrain::execute_script_state()
{
    if (CState* state = get_state_current())
        state->execute();
}

bool CMonsterBrain::holds(Skills::Word word, float value)
{
    using Skills::Word;

    const auto command = [this] {
        CMonsterSquad* const squad = monster_squad().get_squad(object);
        return squad ? squad->GetCommand(object).type : SC_NONE;
    };

    const CEntityAlive* const enemy = object->EnemyMan.get_enemy();
    const u32 now = Device.dwTimeGlobal;
    switch (word)
    {
    case Word::controlled: return object->m_controlled && object->m_controlled->is_under_control();
    case Word::enemy:
    case Word::engaged: return enemy;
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
    case Word::corpse: return object->CorpseMan.get_corpse();
    case Word::despondent: return object->Morale.is_despondent();
    case Word::health_below: return object->conditions().GetHealth() < value;
    case Word::at_home: return object->Home->at_home();
    case Word::attacks_on_move: return object->can_attack_on_move();
    case Word::runs_attack: return object->ability_run_attack();
    case Word::rest_ordered: return command() == SC_REST;
    case Word::follow_ordered: return command() == SC_FOLLOW;
    case Word::chance: return Random.randF() < value;
    // What only one species or one choice knows.
    default: return false;
    }
}
