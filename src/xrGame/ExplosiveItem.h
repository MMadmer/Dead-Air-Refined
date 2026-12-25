//////////////////////////////////////////////////////////////////////
// ExplosiveItem.h: класс для вещи которая взрывается под
//					действием различных хитов (канистры,
//					балоны с газом и т.д.)
//////////////////////////////////////////////////////////////////////

#pragma once

#include "Explosive.h"
#include "inventory_item_object.h"
#include "DelayedActionFuse.h"
#include "BlastWave.h"
#include "inventory_item.h"
#include "xrEngine/Feel_Touch.h"

class CGameObject;
class CSE_Abstract;
struct GameEvent;
struct SHit;
namespace combat { struct BlastSource; }

class CExplosiveItem : public CInventoryItemObject, public CDelayedActionFuse, public CExplosive
{
private:
    using inherited = CInventoryItemObject;

public:
    CExplosiveItem();
    ~CExplosiveItem() override;

    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override { return CInventoryItemObject::net_Spawn(DC); }
    void net_Destroy() override;
    void net_Export(NET_Packet& P) override { CInventoryItemObject::net_Export(P); }
    CGameObject* cast_game_object() override { return this; }
    CExplosive* cast_explosive() override { return this; }
    IDamageSource* cast_IDamageSource() override { return CExplosive::cast_IDamageSource(); }
    combat::BlastSource ExplosionSource() override { return BlastFromBoxOf(*this); }
    void ActivateExplosionBox(const Fvector& size, Fvector& in_out_pos) override;
    void OnEvent(const GameEvent& event) override;
    void Hit(SHit* pHDS) override;
    void shedule_Update(u32 dt) override;
    bool shedule_Needed() override;

    void UpdateCL() override;
    void ChangeCondition(float fDeltaCondition) override { CInventoryItem::ChangeCondition(fDeltaCondition); };
    void StartTimerEffects() override;
};
