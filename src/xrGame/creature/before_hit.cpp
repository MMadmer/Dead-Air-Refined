// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "creature/before_hit.h"

#include "base/Hit.h"
#include "base/ModEvents.h"
#include "object/entity_alive.h"
#include "object/GameObject.h"
#include "object/script_game_object.h"
#include "object/script_hit.h"

namespace BeforeHit
{
namespace
{
const ModEvents::Event s_person{"npc_on_before_hit"}, s_mutant{"monster_on_before_hit"};

void say_wrong(const CEntityAlive& struck, const pcstr field)
{
    static bool said = false;
    if (!std::exchange(said, true))
        Msg("! [MODS] before a hit on [%s]: its %s is no number a hit may have and stays as it was",
            struck.cNameSect().c_str(), field);
}

bool takes(const ModEvents::Event& event, const CEntityAlive& struck, SHit& hit)
{
    if (!event.heard() || !struck.g_Alive())
        return true;

    // Lua has a copy of its own, which a handler may keep.
    CScriptHit own(hit, CGameObject::lua_game_object(hit.who));
    const luabind::object shown(GEnv.ScriptEngine->lua(), own);
    if (!event.ask(struck.lua_game_object(), shown, hit.boneID))
        return false;

    CScriptHit* const none = nullptr;
    const CScriptHit* const changed = luabind::object_cast_nothrow<CScriptHit*>(shown, none);
    if (const pcstr wrong = changed ? changed->change(hit) : nullptr)
        say_wrong(struck, wrong);
    return true;
}
} // namespace

bool people_heard() { return s_person.heard(); }
bool person_takes(const CEntityAlive& person, SHit& hit) { return takes(s_person, person, hit); }
bool mutant_takes(const CEntityAlive& mutant, SHit& hit) { return takes(s_mutant, mutant, hit); }
} // namespace BeforeHit
