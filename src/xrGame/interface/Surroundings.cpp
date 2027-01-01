// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/Surroundings.h"

#include "alife/map_location.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "item/Weapon.h"
#include "item/inventory_item.h"
#include "level/GameTask.h"
#include "level/GametaskManager.h"
#include "level/map_manager.h"
#include "object/Level.h"
#include "object/map_route.h"
#include "place/CustomZone.h"
#include "player/Acquaintance.h"
#include "player/Actor.h"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_object_list.h"
#include "xrInterface/Model/Hud.h"

namespace
{
struct Telling
{
    float sight, reach, distance_step, before_it;
    u32 told_most;
    void Read(const Tuning::Section& in)
    {
        in(sight, "sight");
        in(reach, "reach");
        in(told_most, "told_most");
        in(distance_step, "distance_step", 0.1f);
        in(before_it, "before_it");
    }
};
const Tuning::Table<Telling> g_telling{"engine_surroundings"};

pcstr words(pcstr id) { return StringTable().translate(id).c_str(); }

// "slightly left, 20 metres"
xr_string where(const Fvector& place)
{
    static constexpr pcstr sides[] = {"st_say_ahead", "st_say_ahead_right", "st_say_right", "st_say_behind_right", "st_say_behind",
        "st_say_behind_left", "st_say_left", "st_say_ahead_left"};
    const Fvector& eye = Device.vCameraPosition;
    const Fvector& way = Device.vCameraDirection;
    const float turn = std::atan2(place.x - eye.x, place.z - eye.z) - std::atan2(way.x, way.z);
    xr_string told = words(sides[std::lround(turn / PI_DIV_4) & 7]);

    // By steps: a voice has no time for more.
    const float step = g_telling->distance_step;
    const float metres = eye.distance_to(place);
    string64 distance;
    xr_sprintf(distance, ", %d %s", int(std::lround(metres / step) * step), words("st_say_metres"));
    return told + ", " + (metres < step ? words("st_say_near") : distance + 2);
}

bool in_sight(const Fvector& place)
{
    const Fvector& eye = Device.vCameraPosition;
    Fvector way = Fvector{place}.sub(eye);
    const float range = way.magnitude() - g_telling->before_it;
    return range <= 0.f || !Level().ObjectSpace.RayTest(eye, way.normalize(), range, collide::rqtStatic, nullptr, nullptr);
}

xr_string name_of_beast(const CBaseMonster& beast)
{
    string128 id;
    strconcat(sizeof(id), id, "st_say_", beast.get_monster_class_name());
    const shared_str known = StringTable().translate(id);
    return known == id ? words("st_say_mutant") : known.c_str();
}

xr_string name_of(CGameObject& object, const SceneMark mark)
{
    if (const CBaseMonster* const beast = object.cast_base_monster(); beast && mark == SceneMark::Enemy)
        return name_of_beast(*beast);
    if (object.cast_entity_alive())
    {
        return words(mark == SceneMark::Enemy ? "st_say_enemy" : mark == SceneMark::Friend ? "st_say_friend" :
                mark == SceneMark::Neutral ? "st_say_neutral" : "st_say_body");
    }
    if (const CInventoryItem* const item = object.cast_inventory_item())
        return item->NameItem();
    return words("st_say_box");
}

struct Sight
{
    float metres;
    Fvector place;
    xr_string name;
};

void add(xr_string& told, xr_vector<Sight>& sights)
{
    std::ranges::sort(sights, {}, &Sight::metres);
    if (sights.size() > g_telling->told_most)
        sights.resize(g_telling->told_most);
    for (const Sight& sight : sights)
        told += " " + sight.name + ", " + where(sight.place) + ".";
}

void add_state(xr_string& told, CActor& player)
{
    const ui::Hud& hud = ui::hud();
    string256 line;
    xr_sprintf(line, "%s %d.", words("st_say_health"), int(std::lround(player.GetfHealth() * 100.f)));
    told += line;
    if (hud.bleeds)
        told += xr_string(" ") + words("st_say_bleeding") + ".";
    if (const CWeapon* const weapon = smart_cast<CWeapon*>(player.inventory().ActiveItem()))
    {
        xr_sprintf(line, " %s, %d, %s %d.", weapon->NameItem(), weapon->GetAmmoElapsed(), words("st_say_in_reserve"),
            weapon->GetSuitableAmmoTotal());
        told += line;
    }
}

void add_task(xr_string& told, const CActor& player)
{
    CGameTask* const task = Level().GameTaskManager().ActiveTask();
    CMapLocation* const mark = task ? Level().MapManager().Find(task->LinkedMapLocation()) : nullptr;
    if (!mark)
        return;
    const bool here = mark->GetLevelName() == Level().name();
    const CSE_ALifeDynamicObject* const object = here ? nullptr : mark->ServerObject();
    const Fvector* const exit = object ? Level().MapManager().Routes().WayOut(player, object->m_tGraphID) : nullptr;
    if (here || exit)
        told += xr_string(" ") + words("st_say_task") + ", " + where(here ? mark->GetPosition() : *exit) + ".";
}
} // namespace

xr_string tell_surroundings()
{
    CActor* const player = Actor();
    if (!player || !player->g_Alive())
        return {};

    xr_vector<Sight> living, zones, things;
    const CObjectList& objects = Level().Objects;
    for (u32 i = 0; i < objects.o_count(); ++i)
    {
        IGameObject* const each = const_cast<CObjectList&>(objects).o_get_by_iterator(i);
        CGameObject* const object = each && !each->getDestroy() && !each->H_Parent() ? smart_cast<CGameObject*>(each) : nullptr;
        if (!object || object == player)
            continue;
        const float metres = Device.vCameraPosition.distance_to(object->Position());
        if (metres > g_telling->sight)
            continue;

        if (const CCustomZone* const zone = object->cast_custom_zone())
        {
            // One without a sign of its own is not seen by anybody.
            if (metres <= g_telling->reach && zone->IsEnabled() && pSettings->line_exist(object->cNameSect(), "idle_particles"))
                zones.push_back({metres, object->Position(), words("st_say_anomaly")});
            continue;
        }
        const SceneMark mark = who_is(*object, *player);
        if (mark == SceneMark::None || !object->getVisible())
            continue;
        const bool thing = mark == SceneMark::Thing;
        Fvector middle;
        object->Center(middle);
        if ((!thing || metres <= g_telling->reach) && in_sight(middle))
            (thing ? things : living).push_back({metres, middle, name_of(*object, mark)});
    }

    xr_string told;
    add_state(told, *player);
    add(told, living);
    add(told, zones);
    add(told, things);
    add_task(told, *player);
    return told;
}
