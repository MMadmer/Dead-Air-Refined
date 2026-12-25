#include "pch_script.h"
#include "artefact_kinds.h"
#include "parts/object_kind_script.h"
#include "Artefact.h"
#include "GameObject.h"

void CArtefact::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CArtefact, CGameObject>("CArtefact")
            .def(constructor<>())
            .def("FollowByPath", &CArtefact::FollowByPath)
            .def("SwitchVisibility", &CArtefact::SwitchVisibility)
            .def("GetAfRank", &CArtefact::GetAfRank)
            .def("AdditionalInventoryWeight", &CArtefact::AdditionalInventoryWeight)
    ];

    register_kinds<CArtefact, CMercuryBall, CBlackDrops, CBlackGraviArtefact, CBastArtefact, CDummyArtefact, CZudaArtefact,
        CThornArtefact, CFadedBall, CElectricBall, CRustyHairArtefact, CGalantineArtefact, CGraviArtefact>(luaState);
}
