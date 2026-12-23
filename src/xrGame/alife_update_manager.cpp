////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_update_manager.h
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator update manager
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "alife_update_manager.h"
#include "alife_simulator_header.h"
#include "alife_time_manager.h"
#include "frame_systems.h"
#include "alife_graph_registry.h"
#include "alife_schedule_registry.h"
#include "alife_spawn_registry.h"
#include "alife_object_registry.h"
#include "ef_storage.h"
#include "xrServer.h"
#include "Level.h"
#include "xrAICore/Navigation/graph_engine.h"
#include "restriction_space.h"
#include "xrEngine/profiler.h"
#include "mt_config.h"
#include "xms_game.h"
#include "alife_storage_manager.h"
#include "saved_game_wrapper.h"
#include "xms_world.h"
#include "Actor.h"

#include <optional>

using namespace ALife;

extern string_path g_last_saved_game;

namespace
{
// The vehicle the player leaves the level in. Its server object stands at the destination while the save is made: around
// the player as it did here, turned with him, as high over the ground as it was.
class CarriedVehicle
{
    CSE_ALifeDynamicObject* m_object{};
    CSE_PHSkeleton* m_body{};
    GameGraph::_GRAPH_ID m_graph_vertex{};
    u32 m_level_vertex{};
    Fvector m_position{};
    Fvector m_angles{};
    SPHBonesData m_bones;

    // The height of the vehicle's origin over the AI map's ground.
    float height() const
    {
        const CLevelGraph& ground = ai().level_graph();
        if (!ground.valid_vertex_position(m_position))
            return 0.f;
        const u32 vertex = ground.vertex_id(m_position);
        if (!ground.valid_vertex_id(vertex))
            return 0.f;
        return clampr(m_position.y - ground.vertex_plane_y(vertex, m_position.x, m_position.z), 0.f, 1.f);
    }

public:
    // `player` is the driver's place in the world, `destination` the server's player, already there.
    CarriedVehicle(CSE_ALifeDynamicObject* object, const Fmatrix& player, const CSE_ALifeCreatureActor& destination)
        : m_object(object)
    {
        if (!m_object)
            return;
        m_graph_vertex = m_object->m_tGraphID;
        m_level_vertex = m_object->m_tNodeID;
        m_position = m_object->o_Position;
        m_angles = m_object->o_Angle;

        float heading, pitch, bank;
        player.getHPB(heading, pitch, bank);
        Fmatrix motion;
        motion.setHPB(destination.o_Angle.y - heading, 0.f, 0.f);
        Fvector seat;
        motion.transform_dir(seat, player.c);
        motion.c.sub(destination.o_Position, seat);
        motion.c.y = destination.o_Position.y + height() - m_position.y;

        m_object->m_tGraphID = destination.m_tGraphID;
        m_object->m_tNodeID = destination.m_tNodeID;
        motion.transform_tiny(m_object->o_Position);
        Fmatrix pose;
        pose.setXYZ(m_angles);
        pose.mulA_43(motion);
        pose.getXYZ(m_object->o_Angle);

        m_body = smart_cast<CSE_PHSkeleton*>(m_object);
        if (m_body && m_body->_flags.test(CSE_PHSkeleton::flSavedData))
        {
            m_bones = m_body->saved_bones;
            m_body->saved_bones.move(motion);
        }
        else
            m_body = nullptr;
    }
    CarriedVehicle(const CarriedVehicle&) = delete;
    CarriedVehicle& operator=(const CarriedVehicle&) = delete;

    ~CarriedVehicle()
    {
        if (!m_object)
            return;
        m_object->m_tGraphID = m_graph_vertex;
        m_object->m_tNodeID = m_level_vertex;
        m_object->o_Position = m_position;
        m_object->o_Angle = m_angles;
        if (m_body)
            m_body->saved_bones = std::move(m_bones);
    }
};
} // namespace

class CSwitchPredicate
{
private:
    CALifeSwitchManager* m_switch_manager;

public:
    IC CSwitchPredicate(CALifeSwitchManager* switch_manager) { m_switch_manager = switch_manager; }
    IC bool operator()(CALifeLevelRegistry::_iterator& i, u64 cycle_count, bool) const
    {
        if ((*i).second->m_switch_counter == cycle_count)
            return (false);

        (*i).second->m_switch_counter = cycle_count;
        return (true);
    }

    IC void operator()(CALifeLevelRegistry::_iterator& i, u64 cycle_count) const
    {
        m_switch_manager->switch_object((*i).second);
    }
};

CALifeUpdateManager::CALifeUpdateManager(xrServer* server, LPCSTR section)
    : CALifeSimulatorBase(server, section), CALifeSwitchManager(server, section),
      CALifeSurgeManager(server, section), CALifeStorageManager(server, section)
{
    shedule.t_min = pSettings->r_s32(section, "schedule_min");
    shedule.t_max = pSettings->r_s32(section, "schedule_max");
    shedule_register();

    m_max_process_time = pSettings->r_s32(section, "process_time");
    m_update_monster_factor = pSettings->r_float(section, "update_monster_factor");
    m_objects_per_update = pSettings->r_u32(section, "objects_per_update");
    m_changing_level = false;
    m_first_time = true;
}

CALifeUpdateManager::~CALifeUpdateManager()
{
    shedule_unregister();
    GameFrame::offline_life.cancel<&CALifeUpdateManager::update>(this);
}

float CALifeUpdateManager::shedule_Scale() const
{
    return (.5f); // (schedule_min + schedule_max)*0.5f
}

void CALifeUpdateManager::update_switch()
{
    init_ef_storage();

    START_PROFILE("ALife/switch");
    graph().level().update(CSwitchPredicate(this), Device.dwPrecacheFrame > 0);
    // Safe point: the registry traversal has finished, releases cannot break its iterator.
    flush_pending_release();
    STOP_PROFILE
}

void CALifeUpdateManager::update_scheduled(bool init_ef)
{
    if (init_ef)
        init_ef_storage();

    START_PROFILE("ALife/scheduled");
    scheduled().update();
    STOP_PROFILE
}

void CALifeUpdateManager::update()
{
    update_switch();
    update_scheduled(false);
}

void CALifeUpdateManager::shedule_Update(u32 dt)
{
    ScheduledBase::shedule_Update(dt);

    if (!initialized())
        return;

    if (!m_first_time && g_mt_config.test(mtALife))
    {
        GameFrame::offline_life.add<&CALifeUpdateManager::update>(this);
        return;
    }

    m_first_time = false;

    START_PROFILE("ALife/update")
    update();
    STOP_PROFILE
}

void CALifeUpdateManager::set_process_time(int microseconds)
{
    const float processTimeSeconds =
        float(microseconds) * (1.f - update_monster_factor()) / 1000000.f;
    graph().set_process_time(processTimeSeconds);
    // What the offline world updates beyond objects_per_update, to keep its pace in a long frame.
    scheduled().set_process_time(float(microseconds) / 1000000.f);
}

void CALifeUpdateManager::objects_per_update(const u32& objects_per_update)
{
    scheduled().objects_per_update(objects_per_update);
}

void CALifeUpdateManager::init_ef_storage() const { ai().ef_storage().alife_evaluation(true); }
bool CALifeUpdateManager::change_level(NET_Packet& net_packet)
{
    if (m_changing_level)
        return (false);

    // XMS world: every level change passes here - a level changer, a guide, a script, the
    // faction start. Peeked before the Lua hook below, which reads the same packet.
    {
        const u32 packet_pos = net_packet.r_pos;
        GameGraph::_GRAPH_ID dest_vertex = GameGraph::_GRAPH_ID(-1);
        net_packet.r(&dest_vertex, sizeof(dest_vertex));
        net_packet.r_pos = packet_pos;
        // a module's Player Start placed the actor: the new-game screen's faction start
        // would carry the player straight away from it
        if (XmsWorld::ConsumeFactionJump())
        {
            Msg("* XMS world: the mode's player start stands - the faction start jump is dropped");
            return false;
        }
        if (!XmsWorld::LevelChangeAllowed(dest_vertex))
        {
            Msg("* XMS world: the way to game vertex %u leads out of the mode's area - level change refused",
                u32(dest_vertex));
            return false;
        }
    }

    if (!CALifeStorageManager::wait_for_pending_saves())
    {
        Msg("! Level transition cancelled because a pending save failed");
        return false;
    }

    luabind::functor<void> funct;
    if (GEnv.ScriptEngine->functor("_G.CALifeUpdateManager__on_before_change_level", funct))
        funct(&net_packet);

    //	prepare_objects_for_save		();
    // we couldn't use prepare_objects_for_save since we need
    // get updates from client
    // then change actor server entity
    // then call client net_Save
    // then restore actor server entity
    Level().ClientSend();

    m_changing_level = true;

    GameGraph::_GRAPH_ID safe_graph_vertex_id = graph().actor()->m_tGraphID;
    u32 safe_level_vertex_id = graph().actor()->m_tNodeID;
    Fvector safe_position = graph().actor()->o_Position;
    Fvector safe_angles = graph().actor()->o_Angle;
    SRotation safe_torso = graph().actor()->o_torso;

    net_packet.r(&graph().actor()->m_tGraphID, sizeof(graph().actor()->m_tGraphID));
    net_packet.r(&graph().actor()->m_tNodeID, sizeof(graph().actor()->m_tNodeID));
    net_packet.r_vec3(graph().actor()->o_Position);
    net_packet.r_vec3(graph().actor()->o_Angle);

    Level().ClientSave();

    graph().actor()->o_torso.yaw = graph().actor()->o_Angle.y;
    graph().actor()->o_torso.pitch = graph().actor()->o_Angle.x;
    graph().actor()->o_torso.roll = 0.f;

    std::optional<CarriedVehicle> vehicle;
    if (const u16 holder = graph().actor()->m_holderID; holder != 0xffff && g_actor)
        vehicle.emplace(objects().object(holder), Actor()->XFORM(), *graph().actor());

    string256 autosaveName;
    strconcat(sizeof(autosaveName), autosaveName, Core.UserName, " - ", "autosave");
    const xr_string originalServerCommandLine = m_server_command_line->c_str();
    string_path originalSaveName;
    xr_strcpy(originalSaveName, m_save_name);
    LPCSTR temp0 = strchr(m_server_command_line->c_str(), '/');
    // Without the '/' there are no server options to carry over; an xr_string built from null is
    // a crash, not a transition.
    const xr_string serverOptions = temp0 ? temp0 : "";
    const auto saveTransition = [&](pcstr saveName)
    {
        string256 commandLine;
        *m_server_command_line = strconcat(sizeof(commandLine), commandLine, saveName, serverOptions.c_str());
        return save(saveName) && CALifeStorageManager::wait_for_pending_saves();
    };

    // The transition snapshot must capture the temporary destination state before it is restored.
    bool saveSucceeded = saveTransition(autosaveName);
    if (!saveSucceeded)
    {
        string256 recoveryName;
        xr_sprintf(recoveryName, "%s - autosave-%08x", Core.UserName, Device.dwTimeContinual);
        Msg("! Retrying the level-transition snapshot under '%s'", recoveryName);
        saveSucceeded = saveTransition(recoveryName);
    }

    graph().actor()->m_tGraphID = safe_graph_vertex_id;
    graph().actor()->m_tNodeID = safe_level_vertex_id;
    graph().actor()->o_Position = safe_position;
    graph().actor()->o_Angle = safe_angles;
    graph().actor()->o_torso = safe_torso;

    vehicle.reset();

    if (!saveSucceeded)
    {
        *m_server_command_line = originalServerCommandLine.c_str();
        xr_strcpy(m_save_name, originalSaveName);
        // Keep the transition latched so an automatic changer cannot retry the failed save every frame.
        Msg("! Level transition cancelled because its autosave could not be committed");
        return false;
    }

    return (true);
}

#include "xrEngine/IGame_Persistent.h"
void CALifeUpdateManager::new_game(LPCSTR save_name)
{
    g_pGamePersistent->LoadTitle("st_creating_new_game");
    Msg("* Creating new game...");

    unload();
    reload(m_section);
    // The player's mode choice reaches XMS here, before the spawn composer and
    // the graph composer gate anything on it. Only this path: a loaded save
    // restores its own set from the .scov manifest, and a level change always
    // arrives as a load.
    XmsGame::SyncModesFromNewGameOptions();
    spawns().load(save_name);
    graph().on_load();
    server().PerformIDgen(0x0000);
    time_manager().init(m_section);
    VERIFY(can_register_objects());

    can_register_objects(false);
    spawn_new_objects();
    // XMS: seed the applied-spawn ledgers. Everything is freshly spawned, so
    // this creates nothing - it records every module spawn id as applied, and
    // the ledger is what keeps a prop the player later destroys from
    // respawning when a save is loaded (the load path composes late).
    XmsGame::LateSpawnCompose(*this);
    can_register_objects(true);

    CALifeObjectRegistry::OBJECT_REGISTRY::iterator I = objects().objects().begin();
    CALifeObjectRegistry::OBJECT_REGISTRY::iterator E = objects().objects().end();
    for (; I != E; ++I)
        (*I).second->on_register();

#ifdef DEBUG
    save(save_name);
#endif // #ifdef DEBUG

    Msg("* New game is successfully created!");
}

void CALifeUpdateManager::load(LPCSTR game_name, bool no_assert, bool new_only)
{
    g_pGamePersistent->LoadTitle("st_loading_alife_simulator");

#ifdef DEBUG
    Memory.mem_compact();
    u32 memory_usage = Memory.mem_usage();
#endif

    xr_strcpy(g_last_saved_game, game_name);

    if (new_only)
    {
        new_game(game_name);
    }
    else if (!CALifeStorageManager::load(game_name))
    {
        R_ASSERT3(no_assert && xr_strlen(game_name), "Cannot find the specified saved game ", game_name);
        return;
    }

    if (g_pGameLevel)
        Level().OnAlifeSimulatorLoaded();

#ifdef DEBUG
    Msg("* Loading alife simulator is successfully completed (%7.3f Mb)",
        float(Memory.mem_usage() - memory_usage) / 1048576.0);
#endif
    g_pGamePersistent->LoadTitle("st_server_connecting", true, g_pGameLevel->name());
}

void CALifeUpdateManager::reload(LPCSTR section)
{
    CALifeSimulatorBase::reload(section);
    set_process_time((int)m_max_process_time);
    objects_per_update(m_objects_per_update);
}

bool CALifeUpdateManager::load_game(LPCSTR game_name, bool no_assert)
{
    if (CALifeStorageManager::save_capture_active())
    {
        Msg("! Reentrant game load request was rejected during save capture");
        return false;
    }
    if (!CSavedGameWrapper::valid_saved_game(game_name))
    {
        R_ASSERT3(no_assert, "There is no saved game ", game_name);
        return false;
    }
    if (!CALifeStorageManager::validate_load_companions(game_name))
        return false;

    string512 S, S1;
    xr_strcpy(S, m_server_command_line->c_str());
    pstr temp = strchr(S, '/');
    R_ASSERT2(temp, "Invalid server options!");
    strconcat(sizeof(S1), S1, game_name, temp);
    *m_server_command_line = S1;
    return (true);
}

// Scripts reach these with ids that may already be released - VERIFY is a no-op in release builds,
// so the stale id went straight into a dereference.
void CALifeUpdateManager::set_switch_online(ALife::_OBJECT_ID id, bool value)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! set_switch_online: no alife object with id %u", id);
        return;
    }
    object->can_switch_online(value);
}

void CALifeUpdateManager::set_switch_offline(ALife::_OBJECT_ID id, bool value)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! set_switch_offline: no alife object with id %u", id);
        return;
    }
    object->can_switch_offline(value);
}

void CALifeUpdateManager::set_interactive(ALife::_OBJECT_ID id, bool value)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! set_interactive: no alife object with id %u", id);
        return;
    }
    object->interactive(value);
}

void CALifeUpdateManager::jump_to_level(LPCSTR level_name) const
{
    // the developer's jump (console jump_to_level, game.jump_to_level) goes wherever it is
    // told: the mode's area is for the player, not for the person testing the mode
    XmsWorld::AllowNextLevelChange();
    const CGameGraph::SLevel& level = ai().game_graph().header().level(level_name);
    GameGraph::_GRAPH_ID dest = GameGraph::_GRAPH_ID(-1);
    GraphEngineSpace::CGameLevelParams evaluator(level.id());
    bool failed = !ai().graph_engine().search(
        ai().game_graph(), graph().actor()->m_tGraphID, GameGraph::_GRAPH_ID(-1), nullptr, evaluator);
    if (failed)
    {
        Msg("! Cannot build path via game graph from the current level to the level %s!", level_name);
        float min_dist = flt_max;
        Fvector current = ai().game_graph().vertex(graph().actor()->m_tGraphID)->game_point();
        GameGraph::_GRAPH_ID n = ai().game_graph().header().vertex_count();
        for (GameGraph::_GRAPH_ID i = 0; i < n; ++i)
            if (ai().game_graph().vertex(i)->level_id() == level.id())
            {
                float distance = ai().game_graph().vertex(i)->game_point().distance_to_sqr(current);
                if (distance < min_dist)
                {
                    min_dist = distance;
                    dest = i;
                }
            }
        if (!ai().game_graph().vertex(dest))
        {
            Msg("! There is no game vertices on the level %s, cannot jump to the specified level", level_name);
            return;
        }
    }
    else
        dest = (GameGraph::_GRAPH_ID)evaluator.selected_vertex_id();
    NET_Packet net_packet;
    net_packet.w_begin(M_CHANGE_LEVEL);
    net_packet.w(&dest, sizeof(dest));

    u32 vertex_id = ai().game_graph().vertex(dest)->level_vertex_id();
    net_packet.w(&vertex_id, sizeof(vertex_id));

    Fvector level_point = ai().game_graph().vertex(dest)->level_point();
    net_packet.w(&level_point, sizeof(level_point));
    net_packet.w_vec3(Fvector().set(0.f, 0.f, 0.f));
    Level().Send(net_packet);
}

void CALifeUpdateManager::teleport_object(
    ALife::_OBJECT_ID id, GameGraph::_GRAPH_ID game_vertex_id, u32 level_vertex_id, const Fvector& position)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! cannot teleport entity with id %d", id);
        return;
    }

    // A squad member travels with its squad. Moved alone it was switched offline outside the
    // squad (own schedule entry) while the roster kept it, and the squad's next offline switch
    // re-synced it onto this level: a member registered on the level on its own. The online
    // commander's game path does this at a level border (GE_TELEPORT_OBJECT), TeleportSquad for
    // every member.
    if (const auto* member = smart_cast<CSE_ALifeMonsterAbstract*>(object); member && member->m_group_id != 0xffff)
    {
        if (auto* group = smart_cast<CSE_ALifeOnlineOfflineGroup*>(objects().object(member->m_group_id, true)))
            object = group;
    }

#ifdef DEBUG
    if (psAI_Flags.test(aiALife))
    {
        Msg("[LSS] teleporting object [%s][%s][%d] from level [%s], position [%f][%f][%f] to level [%s], position "
            "[%f][%f][%f]",
            object->name_replace(), object->s_name.c_str(), object->ID,
            ai().game_graph().header().level(ai().game_graph().vertex(object->m_tGraphID)->level_id()).name().c_str(),
            VPUSH(ai().game_graph().vertex(object->m_tGraphID)->level_point()),
            ai().game_graph().header().level(ai().game_graph().vertex(game_vertex_id)->level_id()).name().c_str(),
            VPUSH(ai().game_graph().vertex(game_vertex_id)->level_point()));
    }
#endif

    if (object->m_bOnline)
        switch_offline(object);
    graph().change(object, object->m_tGraphID, game_vertex_id);
    object->m_tNodeID = level_vertex_id;
    object->o_Position = position;
    CSE_ALifeMonsterAbstract* monster_abstract = smart_cast<CSE_ALifeMonsterAbstract*>(object);
    if (monster_abstract)
        monster_abstract->m_tNextGraphID = object->m_tGraphID;

    // members stand where the squad's offline update would put them, off every registry
    if (const auto* group = smart_cast<CSE_ALifeOnlineOfflineGroup*>(object))
    {
        for (const auto& entry : group->squad_members())
        {
            CSE_ALifeMonsterAbstract* member = entry.second;
            if (!CSE_Abstract::is_live_object(member))
                continue;
            member->o_Position = group->o_Position;
            member->m_tNodeID = group->m_tNodeID;
            member->m_tGraphID = group->m_tGraphID;
            member->m_fDistance = group->m_fDistance;
            member->m_tNextGraphID = group->m_tGraphID;
        }
    }
}

void CALifeUpdateManager::add_restriction(
    ALife::_OBJECT_ID id, ALife::_OBJECT_ID restriction_id, const RestrictionSpace::ERestrictorTypes& restriction_type)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! cannot add restriction with id %d to the entity with id %d, because there is no creature with the "
            "specified "
            "id",
            restriction_id, id);
        return;
    }

    CSE_ALifeDynamicObject* object_restrictor = objects().object(restriction_id, true);
    if (!object_restrictor)
    {
        Msg("! cannot add restriction with id %d to the entity with id %d, because there is no space restrictor with "
            "the "
            "specified id",
            restriction_id, id);
        return;
    }

    CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
    if (!creature)
    {
        Msg("! cannot add restriction with id %d to the entity with id %d, because there is an object with the "
            "specified "
            "id, but it is not a creature",
            restriction_id, id);
        return;
    }

    CSE_ALifeSpaceRestrictor* restrictor = smart_cast<CSE_ALifeSpaceRestrictor*>(object_restrictor);
    if (!restrictor)
    {
        Msg("! cannot add restriction with id %d to the entity with id %d, because there is an object with the "
            "specified "
            "id, but it is not a space restrictor",
            restriction_id, id);
        return;
    }

    switch (restriction_type)
    {
    case RestrictionSpace::eRestrictorTypeOut: {
#ifdef DEBUG
        if (std::find(creature->m_dynamic_out_restrictions.begin(), creature->m_dynamic_out_restrictions.end(),
                restriction_id) != creature->m_dynamic_out_restrictions.end())
        {
            Msg("! cannot add out-restriction with id %d, name %s to the entity with id %d, name %s, because it is "
                "already "
                "added",
                restriction_id, restrictor->name_replace(), id, creature->name_replace());
            return;
        }
#endif

        creature->m_dynamic_out_restrictions.push_back(restriction_id);

        break;
    }
    case RestrictionSpace::eRestrictorTypeIn: {
#ifdef DEBUG
        if (std::find(creature->m_dynamic_in_restrictions.begin(), creature->m_dynamic_in_restrictions.end(),
                restriction_id) != creature->m_dynamic_in_restrictions.end())
        {
            xrDebug::LogStackTrace("cannot add in-restriction stack trace");
            Msg("! cannot add in-restriction with id %d, name %s to the entity with id %d, name %s, because it is "
                "already "
                "added",
                restriction_id, restrictor->name_replace(), id, creature->name_replace());
            Msg("! Please report this log file to Lain");
            return;
        }
#endif

        creature->m_dynamic_in_restrictions.push_back(restriction_id);

        break;
    }
    default:
    {
        Msg("! Invalid restriction type!");
        return;
    }
    }
}

void CALifeUpdateManager::remove_restriction(
    ALife::_OBJECT_ID id, ALife::_OBJECT_ID restriction_id, const RestrictionSpace::ERestrictorTypes& restriction_type)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! cannot remove restriction with id %d to the entity with id %d, because there is no creature with the "
            "specified id",
            restriction_id, id);
        return;
    }

    CSE_ALifeDynamicObject* object_restrictor = objects().object(restriction_id, true);
    if (!object_restrictor)
    {
        Msg("! cannot remove restriction with id %d to the entity with id %d, because there is no space restrictor "
            "with "
            "the specified id",
            restriction_id, id);
        return;
    }

    CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
    if (!creature)
    {
        Msg("! cannot remove restriction with id %d to the entity with id %d, because there is an object with the "
            "specified id, but it is not a creature",
            restriction_id, id);
        return;
    }

    CSE_ALifeSpaceRestrictor* restrictor = smart_cast<CSE_ALifeSpaceRestrictor*>(object_restrictor);
    if (!restrictor)
    {
        Msg("! cannot remove restriction with id %d to the entity with id %d, because there is an object with the "
            "specified id, but it is not a space restrictor",
            restriction_id, id);
        return;
    }

    switch (restriction_type)
    {
    case RestrictionSpace::eRestrictorTypeOut:
    {
        xr_vector<ALife::_OBJECT_ID>::iterator I = std::find(
            creature->m_dynamic_out_restrictions.begin(), creature->m_dynamic_out_restrictions.end(), restriction_id);
        if (I == creature->m_dynamic_out_restrictions.end())
        {
            Msg("~ cannot remove restriction with id [%d][%s] to the entity with id [%d][%s], because it is not added",
                restriction_id, object_restrictor->name_replace(), id, object->name_replace());
            return;
        }

        creature->m_dynamic_out_restrictions.erase(I);

        break;
    }
    case RestrictionSpace::eRestrictorTypeIn:
    {
        xr_vector<ALife::_OBJECT_ID>::iterator I = std::find(
            creature->m_dynamic_in_restrictions.begin(), creature->m_dynamic_in_restrictions.end(), restriction_id);
        if (I == creature->m_dynamic_in_restrictions.end())
        {
            Msg("~ cannot remove restriction with id [%d][%s] to the entity with id [%d][%s], because it is not added",
                restriction_id, object_restrictor->name_replace(), id, object->name_replace());
            return;
        }

        creature->m_dynamic_in_restrictions.erase(I);

        break;
    }
    default:
    {
        Msg("! Invalid restriction type!");
        return;
    }
    }
}

void CALifeUpdateManager::remove_all_restrictions(
    ALife::_OBJECT_ID id, const RestrictionSpace::ERestrictorTypes& restriction_type)
{
    CSE_ALifeDynamicObject* object = objects().object(id, true);
    if (!object)
    {
        Msg("! cannot remove restrictions to the entity with id %d, because there is no creature with the specified id",
            id);
        return;
    }

    CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
    if (!creature)
    {
        Msg("! cannot remove restriction to the entity with id %d, because there is an object with the specified id, "
            "but "
            "it is not a creature",
            id);
        return;
    }

    switch (restriction_type)
    {
    case RestrictionSpace::eRestrictorTypeOut:
    {
        creature->m_dynamic_out_restrictions.clear();
        break;
    }
    case RestrictionSpace::eRestrictorTypeIn:
    {
        creature->m_dynamic_in_restrictions.clear();
        break;
    }
    default: NODEFAULT;
    }
}
