// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "creature/mind_events.h"

#include "base/ModEvents.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/script_game_object.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"

namespace MindEvents
{
namespace
{
constexpr u16 nobody = u16(-1);

const ModEvents::Event s_person_enemy{"npc_enemy_changed"}, s_person_sees{"npc_enemy_seen"}, s_person_lost{"npc_enemy_lost"},
    s_mutant_enemy{"monster_enemy_changed"}, s_mutant_skill{"monster_skill_started"};

u16 id_of(const CEntityAlive* const creature) { return creature ? creature->ID() : nobody; }

// Null for one who is gone by the end of the frame.
CScriptGameObject* object_of(const u16 id)
{
    return g_pGameLevel && id != nobody ? CGameObject::lua_game_object(Level().Objects.net_Find(id)) : nullptr;
}

void tell_enemy(const ModEvents::Event& event, const u16 self, const u16 enemy, const u16 before)
{
    ModEvents::Later([&event, self, enemy, before] {
        if (CScriptGameObject* const object = object_of(self))
            event.tell(object, object_of(enemy), object_of(before));
    });
}

void tell_contact(const ModEvents::Event& event, const u16 self, const u16 enemy)
{
    ModEvents::Later([&event, self, enemy] {
        CScriptGameObject* const object = object_of(self);
        CScriptGameObject* const other = object_of(enemy);
        if (object && other)
            event.tell(object, other);
    });
}
} // namespace

void person_enemy(const CEntityAlive& person, const CEntityAlive* const enemy, const CEntityAlive* const before)
{
    if (s_person_enemy.heard())
        tell_enemy(s_person_enemy, person.ID(), id_of(enemy), id_of(before));
}

void person_sees(const CEntityAlive& person, const CEntityAlive& enemy)
{
    if (s_person_sees.heard())
        tell_contact(s_person_sees, person.ID(), enemy.ID());
}

void person_lost(const CEntityAlive& person, const CEntityAlive& enemy)
{
    if (s_person_lost.heard())
        tell_contact(s_person_lost, person.ID(), enemy.ID());
}

void mutant_enemy(const CEntityAlive& mutant, const u16 enemy, const u16 before)
{
    if (s_mutant_enemy.heard())
        tell_enemy(s_mutant_enemy, mutant.ID(), enemy, before);
}

void mutant_skill(const CEntityAlive& mutant, const shared_str& skill)
{
    if (!s_mutant_skill.heard())
        return;
    ModEvents::Later([self = mutant.ID(), skill] {
        if (CScriptGameObject* const object = object_of(self))
            s_mutant_skill.tell(object, skill.c_str());
    });
}
} // namespace MindEvents
