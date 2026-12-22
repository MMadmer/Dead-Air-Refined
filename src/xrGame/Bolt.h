#pragma once
#include "Missile.h"
#include "xrPhysics/DamageSource.h"

class CActor;

void RequestInfiniteBoltRestock();
void EnsureInfiniteBoltRestock(CActor& actor);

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

    void Throw() override;
    bool Action(u16 cmd, u32 flags) override;
    bool Useful() const override;
    bool GetBriefInfo(II_BriefInfo& info) override;
    void activate_physic_shell() override;

    bool UsedAI_Locations() override { return false; }
    IDamageSource* cast_IDamageSource() override { return this; }
};
