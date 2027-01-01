// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "interface/window_events.h"

#include "base/ModEvents.h"
#include "object/GameObject.h"
#include "object/script_game_object.h"

namespace
{
const ModEvents::Event s_inventory{"before_inventory"}, s_trade{"before_trade"}, s_search{"before_search"},
    s_wear{"before_wear"};

bool may(const ModEvents::Event& event, const CGameObject* const about)
{
    CScriptGameObject* const object = event.heard() && about ? about->lua_game_object() : nullptr;
    return !object || event.ask(object);
}
} // namespace

namespace window_events
{
bool may_open_bag() { return s_inventory.ask(); }
bool may_trade(const CGameObject* const partner) { return may(s_trade, partner); }
bool may_search(const CGameObject* const searched) { return may(s_search, searched); }

bool may_wear(const CGameObject& thing, const u16 slot)
{
    CScriptGameObject* const object = s_wear.heard() ? thing.lua_game_object() : nullptr;
    return !object || s_wear.ask(object, slot);
}
} // namespace window_events
