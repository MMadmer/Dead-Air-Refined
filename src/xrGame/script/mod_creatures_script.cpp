// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "script/mod_creatures_script.h"

#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/monster_brain.h"
#include "object/script_game_object.h"

namespace CreaturesPart
{
namespace
{
CMonsterBrain* brain_of(const CScriptGameObject* const object)
{
    CBaseMonster* const mutant = object ? smart_cast<CBaseMonster*>(&object->object()) : nullptr;
    return mutant ? mutant->Brain.get() : nullptr;
}

// (object, name, raised) -> taken; nil when the object has no brain of skills
luabind::object set_flag(lua_State* const L, const CScriptGameObject* const object, const pcstr name, const bool raised)
{
    CMonsterBrain* const brain = brain_of(object);
    return brain ? luabind::object(L, brain->flags().set(name, raised)) : luabind::object();
}

bool flag(const CScriptGameObject* const object, const pcstr name)
{
    CMonsterBrain* const brain = brain_of(object);
    return brain && name && brain->flags().raised(name);
}

pcstr skill(const CScriptGameObject* const object)
{
    const CMonsterBrain* const brain = brain_of(object);
    return brain ? brain->skill() : nullptr;
}

void bind(lua_State* const L)
{
    using namespace luabind;
    module(L)
    [
        def("xms_native_creature_set_flag", &set_flag),
        def("xms_native_creature_flag", &flag),
        def("xms_native_creature_skill", &skill)
    ];
}

constexpr pcstr lua = R"lua(
xms.creatures_api = 1
xms.creatures = {}
local log = xms_native_log
local set_flag, flag, skill = xms_native_creature_set_flag, xms_native_creature_flag, xms_native_creature_skill

local function asked(call, creature, name)
    if type(creature) == "userdata" and type(name) == "string" then return true end
    log("! xms.creatures." .. call .. ": an object of the game and a name are needed")
    return false
end

-- Raises the flag that `flag:<name>` in the skills of the mutant asks for, or takes it down. False: it is not done.
function xms.creatures.set_flag(mutant, name, raised)
    if not asked("set_flag", mutant, name) then return false end
    local taken = set_flag(mutant, name, raised and true or false)
    if taken then return true end
    log("! xms.creatures.set_flag: [" .. name .. "] " .. (taken == nil and "is for a mutant with a brain of skills alone"
        or "is no name of a flag, or the mutant has 32 already"))
    return false
end

function xms.creatures.flag(mutant, name) return asked("flag", mutant, name) and flag(mutant, name) end

-- The row of its skills the mutant goes by now, nil for none.
function xms.creatures.skill(mutant) return asked("skill", mutant, "") and skill(mutant) or nil end
)lua";
} // namespace
} // namespace CreaturesPart

const ModApi::Part ModApi::creatures{"creatures", &CreaturesPart::bind, CreaturesPart::lua};
