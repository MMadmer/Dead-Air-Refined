#ifndef ACTOR_MP_SERVER_H
#define ACTOR_MP_SERVER_H

#include "xrServer_Objects_ALife_Monsters.h"
#include "actor_mp_state.h"

class CSE_ActorMP : public CSE_ALifeCreatureActor
{
private:
    using inherited = CSE_ALifeCreatureActor;

private:
    actor_mp_state_holder m_state_holder;
    bool m_ready_to_update;

private:
    void fill_state(actor_mp_state& state);

public:
    CSE_ActorMP(LPCSTR section);
    void UPDATE_Read(NET_Packet& packet) override;
    void UPDATE_Write(NET_Packet& packet) override;
    void STATE_Read(NET_Packet& packet, u16 size) override;
    void STATE_Write(NET_Packet& packet) override;
    BOOL Net_Relevant() override;

    void on_death(CSE_Abstract* killer) override;
};

#endif // ACTOR_MP_SERVER_H
