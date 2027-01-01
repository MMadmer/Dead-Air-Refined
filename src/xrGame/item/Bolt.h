#pragma once
#include "item/Missile.h"
#include "xrPhysics/DamageSource.h"

class CActor;
struct ItemBrief;

class IPlayer;

void RequestInfiniteBoltRestock();
void EnsureInfiniteBoltRestock(IPlayer& player);

class CBolt : public CMissile, public IDamageSource
{
    using inherited = CMissile;
    u16 m_thrower_id;

public:
    CBolt();
    ~CBolt() override;

    void Load(LPCSTR section) override;
    void OnH_A_Chield() override;

    void SetInitiator(u16 id) override;
    u16 Initiator() override;

    void OnStateSwitch(u32 state, u32 old_state) override;
    void Throw() override;
    bool Action(u16 cmd, u32 flags) override;
    bool Useful() const override;
    ItemBrief Brief() const override;
    void activate_physic_shell() override;

    bool UsedAI_Locations() override { return false; }
    IDamageSource* cast_IDamageSource() override { return this; }
};
