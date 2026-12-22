#pragma once

#include "game_sv_mp.h"

class game_sv_mp_script : public game_sv_mp
{
    using inherited = game_sv_mp;

private:
    void Create(shared_str& options) override;

public:
    game_sv_mp_script() : inherited(){};
    ~game_sv_mp_script() override{};
    virtual void Create(LPCSTR options){};
    void Update() override { inherited::Update(); };
    void OnPlayerConnect(ClientID id_who) override;
    void OnPlayerDisconnect(ClientID id_who, pstr Name, u16 GameID) override;

    void net_Export_State(NET_Packet& P, ClientID id_to) override;
    void OnEvent(NET_Packet& P, u16 type, u32 time, ClientID sender) override;
    virtual game_PlayerState* createPlayerState() { return inherited::createPlayerState(nullptr); };
    virtual void OnPlayerKillPlayer(ClientID id_killer, ClientID id_killed){};
    void OnPlayerHitPlayer(u16 id_hitter, u16 id_hitted, NET_Packet& P) override{}; //игрок получил Hit
    BOOL OnTouch(u16 eid_who, u16 eid_target, BOOL bForced = FALSE) override
    {
        return true;
    }; // TRUE=allow ownership, FALSE=denied
    void OnDetach(u16 eid_who, u16 eid_target) override{};

protected:
    void SetHitParams(NET_Packet* P, float impulse, float power);
    float GetHitParamsPower(NET_Packet* P);
    float GetHitParamsImpulse(NET_Packet* P);
    void switch_Phase(u32 new_phase) override;
    void SpawnPlayer(ClientID id, LPCSTR N, LPCSTR SkinName, RPoint rp);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(game_sv_mp);
};
