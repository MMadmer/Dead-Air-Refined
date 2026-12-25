// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch_script.h"

#include "creature/ai/monsters/species.h"
#include "creature/ai/monsters/parts/veil.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "object/GameObject.h"

namespace
{
template <class Species>
void export_species(lua_State* luaState, pcstr name)
{
    using namespace luabind;

    module(luaState)
    [
        class_<Species, CGameObject>(name)
            .def(constructor<>())
    ];
}
} // namespace

void CAI_Bloodsucker::force_visibility_state(int state)
{
    if (Veil* const veil = part<Veil>())
        veil->force(Veil::State(state));
}

void CAI_Bloodsucker::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CAI_Bloodsucker, CGameObject>("CAI_Bloodsucker")
            .def(constructor<>())
            .def("force_visibility_state", &CAI_Bloodsucker::force_visibility_state)
    ];
}

void CAI_Boar::script_register(lua_State* luaState) { export_species<CAI_Boar>(luaState, "CAI_Boar"); }
void CBurer::script_register(lua_State* luaState) { export_species<CBurer>(luaState, "CBurer"); }
void CController::script_register(lua_State* luaState) { export_species<CController>(luaState, "CController"); }
void CCat::script_register(lua_State* luaState) { export_species<CCat>(luaState, "CCat"); }
void CChimera::script_register(lua_State* luaState) { export_species<CChimera>(luaState, "CChimera"); }
void CAI_Dog::script_register(lua_State* luaState) { export_species<CAI_Dog>(luaState, "CAI_Dog"); }
void CAI_Flesh::script_register(lua_State* luaState) { export_species<CAI_Flesh>(luaState, "CAI_Flesh"); }
void CFracture::script_register(lua_State* luaState) { export_species<CFracture>(luaState, "CFracture"); }
void CAI_PseudoDog::script_register(lua_State* luaState) { export_species<CAI_PseudoDog>(luaState, "CAI_PseudoDog"); }
void CPoltergeist::script_register(lua_State* luaState) { export_species<CPoltergeist>(luaState, "CPoltergeist"); }
void CPsyDog::script_register(lua_State* luaState) { export_species<CPsyDog>(luaState, "CPsyDog"); }
void CPsyDogPhantom::script_register(lua_State* luaState)
{
    export_species<CPsyDogPhantom>(luaState, "CPsyDogPhantom");
}
void CPseudoGigant::script_register(lua_State* luaState) { export_species<CPseudoGigant>(luaState, "CPseudoGigant"); }
void CSnork::script_register(lua_State* luaState) { export_species<CSnork>(luaState, "CSnork"); }
void CTushkano::script_register(lua_State* luaState) { export_species<CTushkano>(luaState, "CTushkano"); }
void CZombie::script_register(lua_State* luaState) { export_species<CZombie>(luaState, "CZombie"); }
