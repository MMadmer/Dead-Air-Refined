#include "pch_script.h"

#include "item/Torch.h"
#include "item/PDA.h"
#include "place/SimpleDetector.h"
#include "place/EliteDetector.h"
#include "place/AdvancedDetector.h"
#include "object/GameObject.h"
#include "place/CustomZone.h"

void CTorch::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<CTorch, CGameObject>("CTorch")
            .def(constructor<>()),
        class_<CPda, CGameObject>("CPda")
            .def(constructor<>()),
        class_<CScientificDetector, CGameObject>("CScientificDetector")
            .def(constructor<>()),
        class_<CEliteDetector, CGameObject>("CEliteDetector")
            .def(constructor<>()),
        class_<CAdvancedDetector, CGameObject>("CAdvancedDetector")
            .def(constructor<>()),
        class_<CSimpleDetector, CGameObject>("CSimpleDetector")
            .def(constructor<>())
    ];
}
