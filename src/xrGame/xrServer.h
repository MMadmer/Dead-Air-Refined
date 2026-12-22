#pragma once

#include "id_generator.h"
#include "packet_queue.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrCore/client_id.h"
#include "xrCore/FTimer.h"

class CSE_Abstract;
class NET_Packet;
class game_sv_GameState;

constexpr u32 NET_Latency = 50; // time in (ms)

using xrS_entities = xr_unordered_map<u16, CSE_Abstract*>;

// The player: the one the server has. Both sides live in one process, a packet goes straight into the other's hands.
struct xrClientData
{
    ClientID ID{ 1 };
    CSE_Abstract* owner{}; // the entity the player is
};

class xrServer
{
    using id_generator_type = CID_Generator<u32, // time identifier type
        u8, // compressed id type
        u16, // id type
        u8, // block id type
        u16, // chunk id type
        0, // min value
        u16(-2), // max value
        256, // block size
        u16(-1) // invalid id
        >;

    struct ServerStatistics
    {
        CStatTimer Update;

        ServerStatistics() { FrameStart(); }
        void FrameStart() { Update.FrameStart(); }
        void FrameEnd() { Update.FrameEnd(); }
    };

    xrS_entities entities;
    id_generator_type m_tID_Generator;
    xr_unique_ptr<xrClientData> m_client;
    game_sv_GameState* game{};
    PacketQueue m_hits; // told to the player with the server's next update
    ServerStatistics stats;

public:
    ~xrServer();

    void Connect(shared_str& options);
    // The player joins: the whole world is sent, and from here on every change of it.
    void ConnectPlayer();
    void Disconnect();
    void Update();
    void SLS_Default();
    void SLS_Clear();

    // What the player says.
    void OnMessage(NET_Packet& P);
    // To the player, once there is one.
    void Send(const NET_Packet& P);

    [[nodiscard]] game_sv_GameState* GetGameState() const { return game; }

    void clear_ids() { m_tID_Generator = id_generator_type(); }
    u16 PerformIDgen(u16 ID) { return m_tID_Generator.tfGetID(ID); }
    void FreeID(u16 ID, u32 time) { m_tID_Generator.vfFreeID(ID, time); }

    // Makes an entity of a spawn packet, or brings the simulator's own (`existing`) online.
    CSE_Abstract* Process_spawn(NET_Packet& P, CSE_Abstract* existing = nullptr);
    void Perform_reject(CSE_Abstract* what, CSE_Abstract* from, int delta);
    void Perform_destroy(CSE_Abstract* object);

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
    void SendHits();
    void Perform_connect_spawn(CSE_Abstract* E, NET_Packet& P);

    void Process_update(NET_Packet& P);
    void Process_save(NET_Packet& P);
    void Process_event(NET_Packet& P);
    void Process_event_ownership(NET_Packet& P, u16 id_parent);
    bool Process_event_reject(NET_Packet& P, u16 id_parent, u16 id_entity, bool send_message = true);
    void Process_event_destroy(NET_Packet& P, u16 id_dest, NET_Packet* pack);
    void Process_event_activate(NET_Packet& P, u16 id_parent, u16 id_entity);
    void Process_event_die(NET_Packet& P, u32 timestamp, u16 id_dest);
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
