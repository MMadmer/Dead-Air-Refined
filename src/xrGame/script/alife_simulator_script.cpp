////////////////////////////////////////////////////////////////////////////
//  Module      : alife_simulator_script.cpp
//  Created     : 25.12.2002
//  Modified    : 13.05.2004
//  Author      : Dmitriy Iassenev
//  Description : ALife Simulator script export
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"

#include "alife/alife_simulator.h"
#include "base/ai_space.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_story_registry.h"
#include "xrScriptEngine/script_engine.hpp"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/restriction_space.h"
#include "alife/alife_graph_registry.h"
#include "alife/alife_spawn_registry.h"
#include "alife/alife_registry_container.h"
#include "alife/xrServer.h"
#include "object/Level.h"
#include "base/story_ids.h"
#include "base/alife_abstract_registry.h"
#include "alife/alife_level_registry.h"
#include "alife/alife_simulator_base.h"
#include "alife/alife_switch_manager.h"
#include "alife/alife_update_manager.h"
#include "base/known_infos.h"
#include "object/script_game_object.h"
#include "alife/server_entity_wrapper.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/alife_space.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "base/xrServer_Space.h"

StoryIds story_ids;
StoryIds spawn_story_ids;

ALife::_STORY_ID story_id_of(const shared_str& name)
{
    const auto it = std::find_if(story_ids.begin(), story_ids.end(), [&](const auto& one) { return one.first == name; });
    return it == story_ids.end() ? INVALID_STORY_ID : ALife::_STORY_ID(it->second);
}

CALifeSimulator* alife() { return (const_cast<CALifeSimulator*>(ai().get_alife())); }

bool valid_object_id(const CALifeSimulator* self, ALife::_OBJECT_ID object_id)
{
    VERIFY(self);
    return (object_id != 0xffff);
}

CSE_ALifeDynamicObject* alife_object(const CALifeSimulator* self, ALife::_OBJECT_ID object_id)
{
    VERIFY(self);
    if (!valid_object_id(self, object_id))
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,"! alife():object(id): invalid id[%u] specified", object_id);
        return nullptr;
    }
    return (self->objects().object(object_id, true));
}

CSE_ALifeDynamicObject* alife_object(const CALifeSimulator* self, pcstr name)
{
    VERIFY(self);
    if (!name)
        return nullptr;

    for (CALifeObjectRegistry::OBJECT_REGISTRY::const_iterator it = self->objects().objects().begin();
         it != self->objects().objects().end(); ++it)
    {
        CSE_ALifeDynamicObject* obj = it->second;
        if (xr_strcmp(obj->name_replace(), name) == 0)
            return (it->second);
    }

    return nullptr;
}

CSE_ALifeDynamicObject* alife_object(const CALifeSimulator* self, ALife::_OBJECT_ID id, bool no_assert)
{
    VERIFY(self);
    return (self->objects().object(id, no_assert));
}

CSE_ALifeDynamicObject* alife_story_object(const CALifeSimulator* self, ALife::_STORY_ID id)
{
    return (self->story_objects().object(id, true));
}

template <typename _id_type>
void generate_story_ids(StoryIds& result, _id_type INVALID_ID, LPCSTR section_name, LPCSTR INVALID_ID_STRING,
    LPCSTR invalid_id_description, LPCSTR invalid_id_redefinition, LPCSTR duplicated_id_description)
{
    result.clear();

    const CInifile* Ini = pGameIni;

    LPCSTR N, V;
    u32 k = 0;
    R_ASSERT(Ini->section_exist(section_name));

    result.reserve(Ini->line_count(section_name) + 1);
    while (Ini->r_line(section_name, k, &N, &V))
    {
        const shared_str& temp = Ini->r_string_wb(section_name, N);

        R_ASSERT3(!strchr(temp.c_str(), ' '), invalid_id_description, temp.c_str());
        R_ASSERT2(xr_strcmp(temp.c_str(), INVALID_ID_STRING), invalid_id_redefinition);

        for (const auto& story : result)
            R_ASSERT3(story.first != temp, duplicated_id_description, temp.c_str());

        result.emplace_back(temp.c_str(), atoi(N));
        ++k;
    }

    result.emplace_back(INVALID_ID_STRING, INVALID_ID);
}

void kill_entity0(CALifeSimulator* alife, CSE_ALifeMonsterAbstract* monster, const GameGraph::_GRAPH_ID& game_vertex_id)
{
    alife->kill_entity(monster, game_vertex_id, nullptr);
}

void kill_entity1(CALifeSimulator* alife, CSE_ALifeMonsterAbstract* monster)
{
    alife->kill_entity(monster, monster->m_tGraphID, nullptr);
}

void add_in_restriction(CALifeSimulator* alife, CSE_ALifeMonsterAbstract* monster, ALife::_OBJECT_ID id)
{
    alife->add_restriction(monster->ID, id, RestrictionSpace::eRestrictorTypeIn);
}

void add_out_restriction(CALifeSimulator* alife, CSE_ALifeMonsterAbstract* monster, ALife::_OBJECT_ID id)
{
    alife->add_restriction(monster->ID, id, RestrictionSpace::eRestrictorTypeOut);
}

void remove_in_restriction(CALifeSimulator* alife, CSE_ALifeMonsterAbstract* monster, ALife::_OBJECT_ID id)
{
    alife->remove_restriction(monster->ID, id, RestrictionSpace::eRestrictorTypeIn);
}

void remove_out_restriction(CALifeSimulator* alife, CSE_ALifeMonsterAbstract* monster, ALife::_OBJECT_ID id)
{
    alife->remove_restriction(monster->ID, id, RestrictionSpace::eRestrictorTypeOut);
}

u32 get_level_id(CALifeSimulator* self) { return (self->graph().level().level_id()); }
CSE_ALifeDynamicObject* CALifeSimulator__create(CALifeSimulator* self, ALife::_SPAWN_ID spawn_id)
{
    const CALifeSpawnRegistry::SPAWN_GRAPH::CVertex* vertex = ai().alife().spawns().spawns().vertex(spawn_id);
    THROW2(vertex, "Invalid spawn id!");

    CSE_ALifeDynamicObject* spawn = smart_cast<CSE_ALifeDynamicObject*>(&vertex->data()->object());
    THROW(spawn);

    CSE_ALifeDynamicObject* object;
    self->create(object, spawn, spawn_id);

    return (object);
}

CSE_Abstract* CALifeSimulator__spawn_item(CALifeSimulator* self, LPCSTR section, const Fvector& position,
    u32 level_vertex_id, GameGraph::_GRAPH_ID game_vertex_id)
{
    THROW(self);
    return (self->spawn_item(section, position, level_vertex_id, game_vertex_id, ALife::_OBJECT_ID(-1)));
}

bool CALifeSimulator__is_inventory_item_section(CALifeSimulator* self, LPCSTR section)
{
    if (!self || !section || !*section || !pSettings->section_exist(section) ||
        !pSettings->line_exist(section, "class"))
    {
        return false;
    }

    CSE_Abstract* object = F_entity_Create(section, true);
    if (!object)
        return false;

    const bool result = !!smart_cast<CSE_ALifeInventoryItem*>(object);
    F_entity_Destroy(object);
    return result;
}

CSE_Abstract* CALifeSimulator__spawn_item2(CALifeSimulator* self, LPCSTR section, const Fvector& position,
    u32 level_vertex_id, GameGraph::_GRAPH_ID game_vertex_id, ALife::_OBJECT_ID id_parent)
{
    if (id_parent == ALife::_OBJECT_ID(-1))
        return (self->spawn_item(section, position, level_vertex_id, game_vertex_id, id_parent));

    CSE_ALifeDynamicObject* object = ai().alife().objects().object(id_parent, true);
    if (!object)
    {
        Msg("! invalid parent id [%d] specified", id_parent);
        return (nullptr);
    }

    if (!object->m_bOnline)
        return (self->spawn_item(section, position, level_vertex_id, game_vertex_id, id_parent));

    NET_Packet packet;
    packet.w_begin(M_SPAWN);
    packet.w_stringZ(section);

    CSE_Abstract* item = self->spawn_item(section, position, level_vertex_id, game_vertex_id, id_parent, false);
    if (!item)
        return nullptr;

    item->Spawn_Write(packet, FALSE);
    self->server().FreeID(item->ID);
    F_entity_Destroy(item);

    u16 dummy;
    packet.r_begin(dummy);
    VERIFY(dummy == M_SPAWN);
    return (self->server().Process_spawn(packet));
}

//Alundaio: Allows to call alife():register(se_obj) manually afterward so that packet editing can be done safely when spawning object with a parent
CSE_Abstract* CALifeSimulator__spawn_item3(CALifeSimulator* self, pcstr section, const Fvector& position,
                                           u32 level_vertex_id, GameGraph::_GRAPH_ID game_vertex_id,
                                           ALife::_OBJECT_ID id_parent, bool reg = true)
{
    if (reg)
        return CALifeSimulator__spawn_item2(self, section, position, level_vertex_id, game_vertex_id, id_parent);

    if (id_parent == ALife::_OBJECT_ID(-1))
        return (self->spawn_item(section, position, level_vertex_id, game_vertex_id, id_parent));

    const auto object = ai().alife().objects().object(id_parent, true);
    if (!object)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "! invalid parent id [%u] specified", id_parent);
        return nullptr;
    }

    if (!object->m_bOnline)
        return (self->spawn_item(section, position, level_vertex_id, game_vertex_id, id_parent));

    CSE_Abstract* item = self->spawn_item(section, position, level_vertex_id, game_vertex_id, id_parent, false);

    return item;
}

CSE_Abstract* CALifeSimulator__spawn_ammo(CALifeSimulator* self, LPCSTR section, const Fvector& position,
    u32 level_vertex_id, GameGraph::_GRAPH_ID game_vertex_id, ALife::_OBJECT_ID id_parent, int ammo_to_spawn)
{
    CSE_ALifeDynamicObject* object = nullptr;
    if (id_parent != ALife::_OBJECT_ID(-1))
    {
        object = ai().alife().objects().object(id_parent, true);
        if (!object)
        {
            GEnv.ScriptEngine->script_log(LuaMessageType::Error, "! invalid parent id [%u] specified", id_parent);
            return (nullptr);
        }
    }

    if (!object || !object->m_bOnline)
    {
        CSE_Abstract* item = self->spawn_item(section, position, level_vertex_id, game_vertex_id, id_parent);
        if (!item)
            return nullptr;

        CSE_ALifeItemAmmo* ammo = smart_cast<CSE_ALifeItemAmmo*>(item);
        THROW(ammo);
        THROW(ammo->m_boxSize >= ammo_to_spawn);
        ammo->a_elapsed = (u16)ammo_to_spawn;

        return (item);
    }

    NET_Packet packet;
    packet.w_begin(M_SPAWN);
    packet.w_stringZ(section);

    CSE_Abstract* item = self->spawn_item(section, position, level_vertex_id, game_vertex_id, id_parent, false);
    if (!item)
        return nullptr;

    CSE_ALifeItemAmmo* ammo = smart_cast<CSE_ALifeItemAmmo*>(item);
    THROW(ammo);
    THROW(ammo->m_boxSize >= ammo_to_spawn);
    ammo->a_elapsed = (u16)ammo_to_spawn;

    item->Spawn_Write(packet, FALSE);
    self->server().FreeID(item->ID);
    F_entity_Destroy(item);

    u16 dummy;
    packet.r_begin(dummy);
    VERIFY(dummy == M_SPAWN);
    return (self->server().Process_spawn(packet));
}

ALife::_SPAWN_ID CALifeSimulator__spawn_id(CALifeSimulator* self, ALife::_SPAWN_STORY_ID spawn_story_id)
{
    return (((const CALifeSimulator*)self)->spawns().spawn_id(spawn_story_id));
}

void CALifeSimulator__release(CALifeSimulator* self, CSE_Abstract* object, bool)
{
    VERIFY(self);
    if (!object)
        return;

    // A script racing the engine for the same object is not fatal: skip with context instead
    // of the former THROW that made the guard below unreachable.
    CSE_ALifeObject* alife_object = smart_cast<CSE_ALifeObject*>(object);
    if (!alife_object)
    {
        Msg("! Cannot release non-ALife object [%s][%d]", object->name_replace(), object->ID);
        return;
    }
    if (!alife_object->m_bOnline)
    {
        self->release(object, true);
        return;
    }

    // One the level has not made an object of yet goes without having had any.
    if (!object->spawn_ticket)
    {
        // It may have asked for its own end in this very frame, or another script for it: the server is asked once.
        if (IGameObject* const onlineObject = Level().Objects.net_Find(object->ID))
            onlineObject->DestroyObject();
        return;
    }

    Level().Post({ GE_DESTROY, object->ID });
}

void CALifeSimulator__release2(CALifeSimulator* self, CSE_Abstract* object)
{
    CALifeSimulator__release(self, object, false);
}

LPCSTR get_level_name(const CALifeSimulator* self, int level_id)
{
    LPCSTR result = ai().game_graph().header().level((GameGraph::_LEVEL_ID)level_id).name().c_str();
    return (result);
}

CSE_ALifeCreatureActor* get_actor(const CALifeSimulator* self)
{
    THROW(self);
    return (self->graph().actor());
}

const KnownInfos* registry(const CALifeSimulator* self, const ALife::_OBJECT_ID& id)
{
    THROW(self);
    return (self->registry<CInfoPortionRegistry>().object(id, true));
}

bool has_info(const CALifeSimulator* self, const ALife::_OBJECT_ID& id, LPCSTR info_id)
{
    const KnownInfos* known_info = registry(self, id);
    return known_info && known_info->Has(info_id);
}

bool dont_has_info(const CALifeSimulator* self, const ALife::_OBJECT_ID& id, LPCSTR info_id)
{
    THROW(self);
    // absurdly, but only because of scriptwriters needs
    return (!has_info(self, id, info_id));
}

void IterateInfo(const CALifeSimulator* alife, const ALife::_OBJECT_ID& id, const luabind::functor<void>& functor)
{
    const KnownInfos* known_info = registry(alife, id);
    if (!known_info)
        return;

    // the function may give and take infos, and forget the object
    const xr_vector<shared_str> ids(known_info->begin(), known_info->end());
    for (const shared_str& it : ids)
        functor(id, it);
}

CSE_Abstract* reprocess_spawn(CALifeSimulator* self, CSE_Abstract* object)
{
    NET_Packet packet;
    packet.w_begin(M_SPAWN);
    packet.w_stringZ(object->s_name);

    object->Spawn_Write(packet, FALSE);
    // The packet of a spawn says how many rounds are loaded, not of what kinds and not that they are the launcher's.
    xr_vector<u8> shells;
    if (auto* const shotgun = smart_cast<CSE_ALifeItemWeaponShotGun*>(object))
        shells = std::move(shotgun->m_AmmoIDs);
    const auto* const with_launcher = smart_cast<CSE_ALifeItemWeaponMagazinedWGL*>(object);
    const bool launcher_mode = with_launcher && with_launcher->m_bGrenadeMode;
    self->server().FreeID(object->ID);
    F_entity_Destroy(object);

    u16 dummy;
    packet.r_begin(dummy);

    CSE_Abstract* const made = self->server().Process_spawn(packet);
    if (auto* const shotgun = smart_cast<CSE_ALifeItemWeaponShotGun*>(made))
    {
        shotgun->m_AmmoIDs = std::move(shells);
        shotgun->set_ammo_elapsed(shotgun->get_ammo_elapsed());
    }
    if (auto* const launcher = smart_cast<CSE_ALifeItemWeaponMagazinedWGL*>(made))
        launcher->m_bGrenadeMode = launcher_mode;
    return made;
}

CSE_Abstract* try_to_clone_object(CALifeSimulator* self, CSE_Abstract* object, pcstr section, const Fvector& position,
                                  u32 level_vertex_id, GameGraph::_GRAPH_ID game_vertex_id, ALife::_OBJECT_ID id_parent,
                                  bool bRegister = true)
{
    CSE_ALifeItemWeaponMagazined* wpnmag = smart_cast<CSE_ALifeItemWeaponMagazined*>(object);
    if (!wpnmag)
        return nullptr;

    CSE_Abstract* absClone = self->spawn_item(section, position, level_vertex_id, game_vertex_id, id_parent, false);
    if (!absClone)
        return nullptr;

    CSE_ALifeItemWeaponMagazined * clone = smart_cast<CSE_ALifeItemWeaponMagazined*>(absClone);
    if (!clone)
    {
        self->server().FreeID(absClone->ID);
        F_entity_Destroy(absClone);
        return nullptr;
    }

    clone->wpn_flags = wpnmag->wpn_flags;
    clone->m_addon_flags = wpnmag->m_addon_flags;
    clone->m_fCondition = wpnmag->m_fCondition;
    clone->m_condition_type = wpnmag->m_condition_type;
    clone->ammo_type = wpnmag->ammo_type;
    clone->m_upgrades = wpnmag->m_upgrades;
    clone->set_ammo_elapsed(wpnmag->get_ammo_elapsed());
    const auto* const shells = smart_cast<CSE_ALifeItemWeaponShotGun*>(wpnmag);
    if (auto* const shotgun = smart_cast<CSE_ALifeItemWeaponShotGun*>(clone); shotgun && shells)
        shotgun->m_AmmoIDs = shells->m_AmmoIDs;
    const auto* const with_launcher = smart_cast<CSE_ALifeItemWeaponMagazinedWGL*>(wpnmag);
    if (auto* const launcher = smart_cast<CSE_ALifeItemWeaponMagazinedWGL*>(clone); launcher && with_launcher)
        launcher->m_bGrenadeMode = with_launcher->m_bGrenadeMode;
    clone->a_current = wpnmag->a_current;

    return bRegister ? reprocess_spawn(self, absClone) : absClone;
}
CSE_Abstract* try_to_clone_object(CALifeSimulator* self, CSE_Abstract* object, pcstr section, const Fvector& position,
    u32 level_vertex_id, GameGraph::_GRAPH_ID game_vertex_id, ALife::_OBJECT_ID id_parent)
{
    return try_to_clone_object(self, object, section, position, level_vertex_id, game_vertex_id, id_parent, true);
}

void set_objects_per_update(CALifeSimulator* self, u32 count)
{
    self->objects_per_update(count);
}

xr_vector<u16>& get_children(const CALifeSimulator* self, CSE_Abstract* object)
{
    VERIFY(self);
    return object->children;
}
//-Alundaio

void iterate_objects(const CALifeSimulator* self, luabind::functor<bool> functor)
{
    THROW(self);
    for (const auto& it : self->objects().objects())
    {
        CSE_ALifeDynamicObject* obj = it.second;
        if (functor(obj))
            return;
    }
}

void set_start_position(Fvector& pos)
{
    g_start_position = pos;
}
void set_start_game_vertex_id(int id)
{
    g_start_game_vertex_id = id;
}

void CALifeSimulator::script_register(lua_State* luaState)
{
    using namespace luabind;
    using namespace luabind::policy;

    module(luaState)
    [
        class_<CALifeSimulator>("alife_simulator")
            .def("valid_object_id", &valid_object_id)
            .def("level_id", &get_level_id)
            .def("level_name", &get_level_name)
            .def("object",
                (CSE_ALifeDynamicObject * (*)(const CALifeSimulator*, ALife::_OBJECT_ID))(alife_object))
            .def("object", (CSE_ALifeDynamicObject * (*)(const CALifeSimulator*, ALife::_OBJECT_ID, bool))(
                               alife_object))
            .def("object", (CSE_ALifeDynamicObject *(*) (const CALifeSimulator*, pcstr))(alife_object))
            .def("story_object", (CSE_ALifeDynamicObject * (*)(const CALifeSimulator*, ALife::_STORY_ID))(
                                     alife_story_object))
            .def("set_switch_online",
                (void (CALifeSimulator::*)(ALife::_OBJECT_ID, bool))(&CALifeSimulator::set_switch_online))
            .def("set_switch_offline",
                (void (CALifeSimulator::*)(ALife::_OBJECT_ID, bool))(&CALifeSimulator::set_switch_offline))
            .def("set_interactive",
                (void (CALifeSimulator::*)(ALife::_OBJECT_ID, bool))(&CALifeSimulator::set_interactive))
            .def("kill_entity", &CALifeSimulator::kill_entity)

            .def("kill_entity", &kill_entity0)
            .def("kill_entity", &kill_entity1)
            .def("add_in_restriction", &add_in_restriction)
            .def("add_out_restriction", &add_out_restriction)
            .def("remove_in_restriction", &remove_in_restriction)
            .def("remove_out_restriction", &remove_out_restriction)
            .def("remove_all_restrictions", &CALifeSimulator::remove_all_restrictions)
            .def("create", &CALifeSimulator__create)
            .def("create", &CALifeSimulator__spawn_item2)
            .def("create", &CALifeSimulator__spawn_item)
            .def("create", &CALifeSimulator__spawn_item3)
            .def("create_ammo", &CALifeSimulator__spawn_ammo)
            .def("is_inventory_item_section", &CALifeSimulator__is_inventory_item_section)
            .def("release", &CALifeSimulator__release)
            .def("release2", &CALifeSimulator__release2)
            .def("spawn_id", &CALifeSimulator__spawn_id)
            .def("actor", &get_actor)
            .def("has_info", &has_info)
            .def("dont_has_info", &dont_has_info)
            .def("switch_distance", static_cast<float (CALifeSimulator::*)() const>(&CALifeSimulator::switch_distance))
            .def("switch_distance", (void (CALifeSimulator::*)(float))
               (&CALifeSimulator::set_switch_distance))
            .def("set_switch_distance", (void (CALifeSimulator::*)(float))
               (&CALifeSimulator::set_switch_distance)) //Alundaio: renamed to set_switch_distance from switch_distance
            //Alundaio: extend alife simulator exports
            .def("teleport_object", &CALifeSimulator::teleport_object)
            .def("iterate_objects", &iterate_objects)
            .def("iterate_info", &IterateInfo)
            .def("clone_weapon", (CSE_Abstract* (*)(CALifeSimulator*, CSE_Abstract*, pcstr, const Fvector&, u32,
                GameGraph::_GRAPH_ID, ALife::_OBJECT_ID))&try_to_clone_object)
            .def("clone_weapon", (CSE_Abstract* (*)(CALifeSimulator*, CSE_Abstract*, pcstr, const Fvector&, u32,
                GameGraph::_GRAPH_ID, ALife::_OBJECT_ID, bool))&try_to_clone_object)
            .def("register", &reprocess_spawn)
            .def("set_objects_per_update", &set_objects_per_update)
            .def("set_process_time", &CALifeSimulator::set_process_time)
            .def("get_children", &get_children, return_stl_iterator()),
            //Alundaio: END

        def("alife", &alife),
        def("set_start_position", &set_start_position),
        def("set_start_game_vertex_id", &set_start_game_vertex_id)
    ];

    class CALifeSimulatorExporter1
    {
    };

    {
        if (story_ids.empty())
            generate_story_ids(story_ids, INVALID_STORY_ID, "story_ids", "INVALID_STORY_ID",
                "Invalid story id description (contains spaces)!", "INVALID_STORY_ID redifinition!",
                "Duplicated story id description!");

        luabind::class_<CALifeSimulatorExporter1> instance("story_ids");

        for (const auto& [name, id] : story_ids)
            instance.enum_("_story_ids")[luabind::value(name.c_str(), id)];

        luabind::module(luaState)[instance];
    }

    class CALifeSimulatorExporter2
    {
    };

    {
        if (spawn_story_ids.empty())
            generate_story_ids(spawn_story_ids, INVALID_SPAWN_STORY_ID, "spawn_story_ids", "INVALID_SPAWN_STORY_ID",
                "Invalid spawn story id description (contains spaces)!", "INVALID_SPAWN_STORY_ID redifinition!",
                "Duplicated spawn story id description!");

        luabind::class_<CALifeSimulatorExporter2> instance("spawn_story_ids");

        for (const auto& [name, id] : spawn_story_ids)
            instance.enum_("_spawn_story_ids")[luabind::value(name.c_str(), id)];

        luabind::module(luaState)[instance];
    }
}
