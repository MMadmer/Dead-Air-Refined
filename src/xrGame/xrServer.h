#pragma once

#include "object_ids.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrCore/client_id.h"
#include "xrCore/FTimer.h"

class CSE_Abstract;
class NET_Packet;
class game_sv_GameState;
struct GameEvent;
struct LevelRestart;
struct SpawnNotice;

using xrS_entities = xr_unordered_map<u16, CSE_Abstract*>;

// The player: the one the server has. Both sides live in one process, a packet goes straight into the other's hands.
struct xrClientData
{
    ClientID ID{ 1 };
    CSE_Abstract* owner{}; // the entity the player is
};

class xrServer
{
    struct ServerStatistics
    {
        CStatTimer Update;

        ServerStatistics() { FrameStart(); }
        void FrameStart() { Update.FrameStart(); }
        void FrameEnd() { Update.FrameEnd(); }
    };

    xrS_entities entities;
    ObjectIds m_ids;
    xr_unique_ptr<xrClientData> m_client;
    game_sv_GameState* game{};
    ServerStatistics stats;
    u32 m_last_ticket{};

public:
    // Holds an entity while the level makes its object: one that is destroyed meanwhile goes when this does.
    class Held
    {
        friend xrServer;
        xrServer& m_server;
        CSE_Abstract* m_entity;
        bool m_destroyed{};

    public:
        Held(xrServer& server, CSE_Abstract& entity);
        ~Held();
        Held(const Held&) = delete;
        Held& operator=(const Held&) = delete;
    };

private:
    Held* m_held{};

public:
    ~xrServer();

    void Connect(shared_str& options);
    // The player joins: the level is told of the whole world, and from here on of every change of it.
    void ConnectPlayer();
    void Disconnect();
    void Update();
    void SLS_Default();
    void SLS_Clear();

    // What a packet says: a spawn, the state of the level's objects, or anything a script writes.
    void OnMessage(NET_Packet& P);
    // What happens to an object of the level: its entity changes at once, and the level is told what the object itself
    // has to hear.
    void Apply(const GameEvent& event);
    // The game of that name in place of the one there is.
    void LoadGame(const shared_str& name);

    [[nodiscard]] game_sv_GameState* GetGameState() const { return game; }

    void clear_ids() { m_ids.Reset(); }
    // The very id that is asked for, which nobody may have, or the next one for 0xffff.
    u16 PerformIDgen(u16 ID);
    void FreeID(u16 ID) { m_ids.GiveBack(ID); }
    [[nodiscard]] ObjectIds& Ids() { return m_ids; }

    // Makes an entity of a spawn packet.
    CSE_Abstract* Process_spawn(NET_Packet& P);
    // An entity of the simulator's own comes to the level.
    void BringOnline(CSE_Abstract& entity);
    // What an object of the level says of itself, for its entity.
    static void ReadState(CSE_Abstract& entity, NET_Packet& P, u32 size);
    // An entity leaves the server with everything it holds, the children first: for good, or only the level, and then it
    // stays the simulator's.
    void Destroy(CSE_Abstract& entity, bool for_good);

    CSE_Abstract* entity_Create(pcstr name);
    void entity_Destroy(CSE_Abstract*& P);
    [[nodiscard]] CSE_Abstract* ID_to_entity(u16 ID) const;
    [[nodiscard]] u32 GetEntitiesNum() const { return u32(entities.size()); }

    [[nodiscard]] shared_str level_name(const shared_str& server_options) const;
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert);

#ifdef DEBUG
    bool verify_entities() const;
    void verify_entity(const CSE_Abstract* entity) const;
#endif

private:
    // To the level, once the player has joined.
    void Tell(const GameEvent& event);
    void Tell(const SpawnNotice& spawn);
    void Tell(const LevelRestart& restart);

    // An entity becomes the server's, and the player's when it is the one he plays.
    void Enter(CSE_Abstract& entity);
    // The level is to make its object, once the player has joined.
    void Announce(CSE_Abstract& entity, bool at_once);

    void Process_update(NET_Packet& P);
    void Process_save(NET_Packet& P);

    bool Take(u16 id_parent, u16 id_entity);
    bool Reject(u16 id_parent, u16 id_entity);
    bool Die(u16 id, u16 id_killer);
    bool MayActivate(u16 id_parent, u16 id_entity) const;
};

#ifdef DEBUG
enum e_dbg_net_Draw_Flags
{
    dbg_draw_actor_alive = (1 << 0),
    dbg_draw_actor_dead = (1 << 1),
    dbg_draw_customzone = (1 << 2),
    dbg_draw_teamzone = (1 << 3),
    dbg_draw_invitem = (1 << 4),
    dbg_draw_actor_phys = (1 << 5),
    dbg_draw_customdetector = (1 << 6),
    dbg_destroy = (1 << 7),
    dbg_draw_autopickupbox = (1 << 8),
    dbg_draw_rp = (1 << 9),
    dbg_draw_climbable = (1 << 10),
    dbg_draw_skeleton = (1 << 11)
};
extern Flags32 dbg_net_Draw_Flags;
#endif
