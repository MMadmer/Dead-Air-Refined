#pragma once

#include "alife_space.h"

class CALifeSimulator;
class CSE_Abstract;
class NET_Packet;
class xrServer;

// The server's half of the game: the simulation of the world, its clock and what an online entity is to it.
class game_sv_GameState
{
    xrServer& m_server;
    CALifeSimulator* m_alife_simulator{};

    // The clock of a level that is played without the simulation.
    u64 m_clock_start{};
    ALife::_TIME_ID m_start_game_time{};
    float m_time_factor{};

public:
    explicit game_sv_GameState(xrServer& server);
    ~game_sv_GameState();

    void Create(shared_str& options);
    void Update();

    [[nodiscard]] bool has_simulator() const { return !!m_alife_simulator; }
    [[nodiscard]] CALifeSimulator& alife() const
    {
        VERIFY(m_alife_simulator);
        return *m_alife_simulator;
    }
    void restart_simulator(pcstr saved_game_name);

    void OnCreate(u16 eid_who);
    void OnTouch(u16 eid_who, u16 eid_what);
    void OnDetach(u16 eid_who, u16 eid_what);
    void on_death(CSE_Abstract* e_dest, CSE_Abstract* e_src);

    [[nodiscard]] ALife::_TIME_ID GetStartGameTime() const;
    [[nodiscard]] ALife::_TIME_ID GetGameTime() const;
    [[nodiscard]] float GetGameTimeFactor() const;
    void SetGameTimeFactor(float time_factor);
    void SetGameTimeFactor(ALife::_TIME_ID game_time, float time_factor);
    // A level's clock starts at the configured pace, whatever the saved game or a script made of it before.
    void StartClock();

    // What is left to be done by the player's side: true when they are to be told.
    bool change_level(NET_Packet& P);
    bool load_game(NET_Packet& P);
    void save_game(NET_Packet& P);
    void switch_distance(NET_Packet& P);

    void teleport_object(NET_Packet& P, u16 id);
    void add_restriction(NET_Packet& P, u16 id);
    void remove_restriction(NET_Packet& P, u16 id);
    void remove_all_restrictions(NET_Packet& P, u16 id);

    void sls_default();
    [[nodiscard]] shared_str level_name(const shared_str& server_options) const;
};
