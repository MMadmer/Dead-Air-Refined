// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "interface/FactionState.h"

#include "base/factions.h"
#include "object/Level.h"
#include "object/relation_registry.h"
#include "player/Actor.h"
#include "xrScriptEngine/script_engine.hpp"

void FactionState::Fill()
{
    if (!id.size())
        return;
    actor_goodwill = 0;
    if (const CActor* const actor = smart_cast<CActor*>(Level().CurrentEntity()))
    {
        CHARACTER_COMMUNITY community;
        community.set(id);
        actor_goodwill = RELATION_REGISTRY::GetCommunityGoodwill(community.index(), actor->object_id());
    }
    for (int i = 0; i < WarStates; ++i)
        war_state[i] = war_state_hint[i] = nullptr;

    luabind::functor<void> fill;
    if (GEnv.ScriptEngine->functor("pda.fill_faction_state", fill))
        fill(this);
}

void FactionState::script_register(lua_State* luaState)
{
    using namespace luabind;
    using State = FactionState;

    module(luaState)
    [
        class_<State>("FactionState")
            .def_readwrite("member_count", &State::member_count)
            .def_readwrite("resource", &State::resource)
            .def_readwrite("power", &State::power)
            .def_readwrite("bonus", &State::bonus)
            .def_readwrite("actor_goodwill", &State::actor_goodwill)

            .property("faction_id", &State::Read<&State::id>, &State::Write<&State::id>)
            .property("name", &State::Read<&State::name>, &State::Write<&State::name>)
            .property("icon", &State::Read<&State::icon>, &State::Write<&State::icon>)
            .property("icon_big", &State::Read<&State::icon_big>, &State::Write<&State::icon_big>)
            .property("target", &State::Read<&State::target>, &State::Write<&State::target>)
            .property("target_desc", &State::Read<&State::target_desc>, &State::Write<&State::target_desc>)
            .property("location", &State::Read<&State::location>, &State::Write<&State::location>)

            .property("war_state1", &State::ReadOne<&State::war_state, 0>, &State::WriteOne<&State::war_state, 0>)
            .property("war_state2", &State::ReadOne<&State::war_state, 1>, &State::WriteOne<&State::war_state, 1>)
            .property("war_state3", &State::ReadOne<&State::war_state, 2>, &State::WriteOne<&State::war_state, 2>)
            .property("war_state4", &State::ReadOne<&State::war_state, 3>, &State::WriteOne<&State::war_state, 3>)
            .property("war_state5", &State::ReadOne<&State::war_state, 4>, &State::WriteOne<&State::war_state, 4>)

            .property("war_state_hint1", &State::ReadOne<&State::war_state_hint, 0>,
                &State::WriteOne<&State::war_state_hint, 0>)
            .property("war_state_hint2", &State::ReadOne<&State::war_state_hint, 1>,
                &State::WriteOne<&State::war_state_hint, 1>)
            .property("war_state_hint3", &State::ReadOne<&State::war_state_hint, 2>,
                &State::WriteOne<&State::war_state_hint, 2>)
            .property("war_state_hint4", &State::ReadOne<&State::war_state_hint, 3>,
                &State::WriteOne<&State::war_state_hint, 3>)
            .property("war_state_hint5", &State::ReadOne<&State::war_state_hint, 4>,
                &State::WriteOne<&State::war_state_hint, 4>)
    ];
}

void FractionState::script_register(lua_State* luaState)
{
    using namespace luabind;
    using State = FractionState;

    module(luaState)
    [
        class_<State>("FractionState")
            .def_readwrite("member_count", &State::member_count)
            .def_readwrite("resource", &State::resource)
            .def_readwrite("power", &State::power)
            .def_readwrite("state_vs", &State::state_vs)
            .def_readwrite("bonus", &State::bonus)
            .def_readwrite("actor_goodwill", &State::actor_goodwill)

            .property("fraction_id", &State::Read<&State::id>, &State::Write<&State::id>)
            .property("name", &State::Read<&State::name>, &State::Write<&State::name>)
            .property("icon", &State::Read<&State::icon>, &State::Write<&State::icon>)
            .property("icon_big", &State::Read<&State::icon_big>, &State::Write<&State::icon_big>)
            .property("target", &State::Read<&State::target>, &State::Write<&State::target>)
            .property("target_desc", &State::Read<&State::target_desc>, &State::Write<&State::target_desc>)
            .property("location", &State::Read<&State::location>, &State::Write<&State::location>)
    ];
}
