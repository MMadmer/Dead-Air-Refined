// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "script/ItemContainerScript.h"

#include "item/Artefact.h"
#include "item/inventory_item.h"
#include "item/item_container.h"
#include "object/PhysicsShellHolder.h"
#include "object/script_game_object.h"
#include "xrScriptEngine/ScriptExporter.hpp"

namespace
{
CInventoryItem* item_of(CScriptGameObject* object)
{
    return object ? smart_cast<CInventoryItem*>(&object->object()) : nullptr;
}
} // namespace

namespace ItemContainerScript
{
bool is_container(CScriptGameObject* container)
{
    const CInventoryItem* const item = item_of(container);
    return item && item->Contents();
}

bool can_hold(CScriptGameObject* container, CScriptGameObject* item)
{
    const CInventoryItem *const box = item_of(container), *const thing = item_of(item);
    return box && thing && item_container::can_hold(*box, *thing);
}

bool put_inside(CScriptGameObject* container, CScriptGameObject* item)
{
    CInventoryItem *const box = item_of(container), *const thing = item_of(item);
    return box && thing && item_container::put_inside(*box, *thing);
}

bool take_out(CScriptGameObject* container, CScriptGameObject* item)
{
    CInventoryItem *const box = item_of(container), *const thing = item_of(item);
    return box && thing && item_container::container_of(*thing) == box && item_container::take_out(*thing);
}

void iterate_contents(CScriptGameObject* container, luabind::functor<bool> visitor)
{
    const CInventoryItem* const box = item_of(container);
    if (!box)
        return;
    for (const CInventoryItem* const thing : item_container::contents(*box))
    {
        if (visitor(thing->object().lua_game_object()) == true)
            return;
    }
}

u32 contents_count(CScriptGameObject* container)
{
    const CInventoryItem* const box = item_of(container);
    return box ? u32(item_container::contents(*box).size()) : 0;
}

CScriptGameObject* container_of(CScriptGameObject* item)
{
    const CInventoryItem* const thing = item_of(item);
    const CInventoryItem* const box = thing ? item_container::container_of(*thing) : nullptr;
    return box ? box->object().lua_game_object() : nullptr;
}

float shielded_radiation(CScriptGameObject* artefact)
{
    const auto* const thing = smart_cast<const CArtefact*>(item_of(artefact));
    return thing ? item_container::shielded_radiation(*thing) : 0.f;
}
} // namespace ItemContainerScript

struct ItemContainerExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void ItemContainerExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState, "item_container")
    [
        def("is_container",
            +[](const pcstr section) { return section && item_container::rules(section) != nullptr; }),
        def("fits",
            +[](const pcstr container, const pcstr item)
            {
                const item_container::Rules* const rules = container ? item_container::rules(container) : nullptr;
                return rules && item && item_container::fits(*rules, item);
            }),
        def("register",
            +[](const pcstr section)
            {
                if (section)
                    item_container::enlist(section);
            })
    ];
}
