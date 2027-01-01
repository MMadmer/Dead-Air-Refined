#include "pch_script.h"
#include "object/Level.h"
#include "level/Level_Bullet_Manager.h"
#include "base/ai_space.h"
#include "alife/alife_storage_manager.h"
#include "object/carried_sounds.h"
#include "object/client_spawn_manager.h"
#include "level/da_ai.h"
#include "level/da_shells.h"
#include "object/da_snow_deformers.h"
#include "object/soft_ground.h"
#include "object/debris.h"
#include "object/frame_systems.h"
#include "object/presence.h"
#include "object/relation_registry.h"
#include "alife/saved_game_wrapper.h"
#include "level/space_restriction_manager.h"
#include "level/spawner.h"
#include "creature/stalker_animation_data_storage.h"
#include "object/surface_fx.h"
#include "base/trade_terms.h"
#include "interface/GameUI.h"
#include "xrInterface/Views/Lessons/UIGameTutorial.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "xrAICore/Navigation/level_graph.h"
#include "xrCore/Tuning.h"
#include "xrEngine/da_ice.h"
#include "xrPhysics/PHCommander.h"
#include "xrScriptEngine/script_engine.hpp"
#include "base/game_event.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "item/InventoryOwner.h"
#include "item/inventory_item.h"
#include "object/GameObject.h"
#include "base/message_queue.h"
#include "xrEngine/Frame/WorkQueue.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/xr_object_list.h"
#include "alife/xrServer.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"

extern bool g_b_ClearGameCaptions;
extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;

namespace
{
constexpr int max_objects_size_in_save = 8 * 1024;

// How often an entity hears of its object.
struct EntityStates
{
    u32 every;

    void Read(const Tuning::Section& in) { in(every, "every", 1, 10'000); }
};
const Tuning::Table<EntityStates> g_entity_states{"engine_entity_states"};

// What a game leaves behind beside its objects. A saved game of the same level is loaded without a new level.
void forget_game()
{
    da_ai_forget();
    RELATION_REGISTRY::ForgetLevel();
    forget_everybodys_trade();
    presence::forget();
    surface_fx::forget();
    carried_sounds::clear();
    debris::forget();
    da_shells::forget();
    da_ice_reset();
    da_snow_deform_reset();
    soft_ground::reset();
}
} // namespace

void CLevel::remove_objects()
{
    const bool b_stored = psDeviceFlags.test(rsDisableObjectsAsCrows);
    psDeviceFlags.set(rsDisableObjectsAsCrows, TRUE);

    Server->SLS_Clear();

    // An object goes over several updates: it is told so, it lets go of what it holds, it is taken out.
    for (int pass = 0; pass < 100; ++pass)
    {
        snd_Events.clear();
        ++Device.dwFrame; // an object is updated once a frame
        ClientReceive();
        Objects.Update();
        Objects.ProcessDestroyQueue();
        if (pass && !Objects.o_count())
            break;
    }
    if (Objects.o_count())
        Msg("! Objects left after the level's removal: %d", Objects.o_count());

    BulletManager().Clear();
    ph_commander().clear();
    ph_commander_scripts().clear();
    forget_game();

    space_restriction_manager().clear();

    psDeviceFlags.set(rsDisableObjectsAsCrows, b_stored);
    g_b_ClearGameCaptions = true;

    GEnv.ScriptEngine->collect_all_garbage();

    stalker_animation_data_storage().clear();

    VERIFY(GEnv.Render);
    GEnv.Render->models_Clear(FALSE);

    GEnv.Render->clear_static_wallmarks();

    client_spawn_manager().clear();

    g_pGamePersistent->destroy_particles(false);
}

void CLevel::net_Stop()
{
    CALifeStorageManager::wait_for_pending_saves();

    Msg("- Disconnect");

    if (CurrentGameUI())
    {
        CurrentGameUI()->HideShownDialogs();
        CurrentGameUI()->GetPdaMenu().Reset();
    }

    if (g_tutorial && !g_tutorial->Persistent())
        g_tutorial->Stop();

    if (g_tutorial2 && !g_tutorial2->Persistent())
        g_tutorial2->Stop();

    bReady = false;

    if (Server)
        remove_objects();
    m_configured = false;

    IGame_Level::net_Stop();

    if (Server)
    {
        Server->Disconnect();
        xr_delete(Server);
    }

    GEnv.ScriptEngine->collect_all_garbage();
}

void CLevel::Post(const GameEvent& event)
{
    if (const std::optional<u32> creature = GameFrame::WorkQueue::CurrentGroup())
        m_held.Push(event, *creature);
    else
        Server->Apply(event);
}

void CLevel::Send(NET_Packet& P)
{
    if (const std::optional<u32> creature = GameFrame::WorkQueue::CurrentGroup())
        m_held.Push(P, *creature);
    else
        Server->OnMessage(P);
}

void CLevel::ApplyHeld()
{
    m_held.Drain([this](const GameEvent& event) { Server->Apply(event); },
        [this](NET_Packet& P) { Server->OnMessage(P); });
}

void CLevel::HearMessages()
{
    ApplyHeld();
    m_messages.Drain(
        [this](const GameEvent& event)
        {
            m_spawner->Before(event.dest);
            cl_Process_Event(event);
        },
        [this](const SpawnNotice& spawn) { m_spawner->Announced(spawn); },
        [this](const LevelRestart& restart) { Restart(restart); });
}

void CLevel::ClientReceive()
{
    HearMessages();
    m_spawner->Update();
}

void CLevel::AnswerInput()
{
    HearMessages();
    m_spawner->MakeArrivals();
}

// Scripts read the way from the packet before the level is left, and may have written it themselves.
void CLevel::ChangeLevel(u16 game_vertex, u32 level_vertex, const Fvector& position, const Fvector& angles)
{
    NET_Packet P;
    P.w_begin(M_CHANGE_LEVEL);
    P.w_u16(game_vertex);
    P.w_u32(level_vertex);
    P.w_vec3(position);
    P.w_vec3(angles);
    Send(P);
}

void CLevel::Restart(const LevelRestart& restart)
{
    // A saved game of this very level is loaded over it. (It may be the one that is being written.)
    CALifeStorageManager::wait_for_pending_saves();
    if (restart.saved_game.size() && ai().get_alife() &&
        CSavedGameWrapper(restart.saved_game.c_str()).level_id() == ai().level_graph().level_id())
    {
        Engine.Event.Defer("Game:QuickLoad", size_t(xr_strdup(restart.saved_game.c_str())), 0);
        return;
    }

    if (Engine.Event.Peek("KERNEL:disconnect"))
        return;

    const auto options = [](const shared_str& text) { return u64(xr_strdup(text ? text.c_str() : "")); };
    Engine.Event.Defer("KERNEL:disconnect");
    Engine.Event.Defer("KERNEL:start", options(m_caServerOptions), options(m_caClientOptions));
}

void CLevel::StateToServer(IGameObject& object, NET_Packet& P)
{
    if (object.getDestroy())
        return;
    CSE_Abstract* const entity = Server->ID_to_entity(object.ID());
    if (!entity || entity->spawn_ticket)
        return;
    P.w_begin(M_UPDATE);
    object.net_Export(P);
    u16 type;
    P.r_begin(type);
    xrServer::ReadState(*entity, P, P.B.count - sizeof(type));
    if (const auto* const item = smart_cast<CInventoryItem*>(&object))
        item->TellEntity(*entity);
}

void CLevel::TellItem(const u16 object_id)
{
    IGameObject* const object = Objects.net_Find(object_id);
    if (!object || !smart_cast<CInventoryItem*>(object))
        return;
    NET_Packet P;
    StateToServer(*object, P);
}

void CLevel::TellPerson(const CSE_ALifeTraderAbstract& person, const bool joined)
{
    IGameObject* const object = Objects.net_Find(person.object_id());
    if (auto* const owner = object ? smart_cast<CInventoryOwner*>(object) : nullptr)
        owner->LearnOf(person, joined);
}

void CLevel::StatesToServer()
{
    // What creatures said in their last run comes first, as in a frame of the game: a box emptied into a magazine is
    // gone, not saved beside it.
    ApplyHeld();

    NET_Packet P;
    for (u32 i = 0; IGameObject* const object = Objects.o_get_by_iterator(i); ++i)
        StateToServer(*object, P);
}

// Every object has its turn once a period: a frame takes those whose share of the period it is, one after another by
// their ids.
void CLevel::StatesOfFrameToServer()
{
    const u32 now = timeServer(), state_period = g_entity_states->every;
    const u32 passed = std::min(now - m_states_time, state_period);
    m_states_time = now;
    m_states_due += passed * Objects.o_count();
    const u32 turns = m_states_due / state_period;
    m_states_due %= state_period;

    NET_Packet P;
    m_states_last = Objects.o_follow(m_states_last, turns, [&](IGameObject& object) { StateToServer(object, P); });
}

u32 CLevel::Objects_net_Save(NET_Packet* _Packet, u32 start, u32 max_object_size)
{
    NET_Packet& Packet = *_Packet;
    u32 position;
    for (; start < Objects.o_count(); start++)
    {
        IGameObject* object = Objects.o_get_by_iterator(start);
        CGameObject* P = smart_cast<CGameObject*>(object);
        if (P && !P->getDestroy() && P->net_SaveRelevant())
        {
            // Budget check BEFORE the write: the old after-write check meant one oversized object
            // ran past the 16 KB packet buffer with only a release no-op VERIFY in the way.
            // Returning without ++ makes this object open the next packet instead.
            if (max_object_size >= (NET_PacketSizeLimit - Packet.w_tell()))
                return start;
            Packet.w_u16(u16(P->ID()));
            Packet.w_chunk_open16(position);
            P->net_Save(Packet);
            Packet.w_chunk_close16(position);
        }
    }
    return ++start;
}

void CLevel::ClientSave()
{
    NET_Packet P;
    u32 start = 0;

    for (;;)
    {
        P.w_begin(M_SAVE_PACKET);

        start = Objects_net_Save(&P, start, max_objects_size_in_save);

        if (P.B.count > 2)
            Send(P);
        else
            break;
    }
}

void CLevel::net_Update()
{
    if (!Server || !m_configured)
        return;

    stats.States.Begin();
    StatesOfFrameToServer();
    stats.States.End();
}
