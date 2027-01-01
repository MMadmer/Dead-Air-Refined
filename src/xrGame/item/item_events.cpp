// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch_script.h"
#include "item/item_events.h"

#include "base/ModEvents.h"
#include "item/Weapon.h"
#include "item/inventory_item.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "object/script_game_object.h"
#include "xrEngine/ObjectRef.h"

namespace item_events
{
namespace
{
const ModEvents::Event s_fired{"weapon_fired"};
const ModEvents::Event s_reload_started{"weapon_reload_started"};
const ModEvents::Event s_reload_ended{"weapon_reload_ended"};
const ModEvents::Event s_fire_mode{"weapon_fire_mode_changed"};
const ModEvents::Event s_launcher{"weapon_launcher_switched"};
const ModEvents::Event s_grenade{"grenade_thrown"};
const ModEvents::Event s_bolt{"bolt_thrown"};
const ModEvents::Event s_explosion{"explosion"};
const ModEvents::Event s_take{"before_take"};
const ModEvents::Event s_lend{"before_item_lent"};
const ModEvents::Event s_used{"item_used"};

CScriptGameObject* for_lua(const IGameObject* const object) { return CGameObject::lua_game_object(object); }

void thrown(const ModEvents::Event& event, const IGameObject* const what, const IGameObject* const thrower)
{
    if (!event.heard())
        return;
    ModEvents::Later([&event, what = handle_of(what), thrower = handle_of(thrower)] {
        if (CScriptGameObject* const flying = for_lua(g_objects.find(what)))
            event.tell(flying, for_lua(g_objects.find(thrower)));
    });
}
} // namespace

void fired(const CWeapon& weapon, const shared_str& ammo, const int shots)
{
    if (s_fired.heard())
        s_fired.tell(for_lua(&weapon), for_lua(weapon.H_Parent()), ammo.c_str(), shots);
}

void reload(const CWeapon& weapon, const bool starts)
{
    if (starts && s_reload_started.heard())
        s_reload_started.tell(for_lua(&weapon), for_lua(weapon.H_Parent()), !!weapon.IsMisfire());
    if (!starts && s_reload_ended.heard())
        s_reload_ended.tell(for_lua(&weapon), for_lua(weapon.H_Parent()));
}

void fire_mode_changed(const CWeapon& weapon, const int mode)
{
    if (s_fire_mode.heard())
        s_fire_mode.tell(for_lua(&weapon), for_lua(weapon.H_Parent()), mode);
}

void launcher_switched(const CWeapon& weapon, const bool on)
{
    if (s_launcher.heard())
        s_launcher.tell(for_lua(&weapon), for_lua(weapon.H_Parent()), on);
}

void grenade_thrown(const IGameObject* const grenade, const IGameObject* const thrower)
{
    thrown(s_grenade, grenade, thrower);
}

void bolt_thrown(const IGameObject* const bolt, const IGameObject* const thrower) { thrown(s_bolt, bolt, thrower); }

void explosion(const IGameObject* const what, const u16 who, const Fvector& place, const float radius)
{
    if (!s_explosion.heard())
        return;
    ModEvents::Later([what = handle_of(what), who = g_objects.expected(who), place, radius] {
        s_explosion.tell(for_lua(g_objects.find(what)), for_lua(g_objects.find(who)), place, radius);
    });
}

bool may_take(const IGameObject& who, const CInventoryItem& item)
{
    return !s_take.heard() || s_take.ask(for_lua(&who), for_lua(&item.object()));
}

bool may_lend(const IGameObject& who, const CInventoryItem& item)
{
    return !s_lend.heard() || s_lend.ask(for_lua(&who), for_lua(&item.object()));
}

void used(const IGameObject& who, const CInventoryItem& item)
{
    if (s_used.heard())
        s_used.tell(for_lua(&who), for_lua(&item.object()));
}
} // namespace item_events
