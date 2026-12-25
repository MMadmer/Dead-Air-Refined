//////////////////////////////////////////////////////////////////////
// ExplosiveRocket.h:	ракета, которой стреляет RocketLauncher
//						взрывается при столкновении
//////////////////////////////////////////////////////////////////////

#pragma once

#include "item/CustomRocket.h"
#include "item/Explosive.h"
#include "item/inventory_item.h"
#include "item/attachable_item.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"

class CRocketLauncher;
class CSE_Abstract;
class CWeapon;
struct GameEvent;
struct SHit;

class CExplosiveRocket : public CCustomRocket, public CInventoryItem, public CExplosive
{
private:
    using inherited = CCustomRocket;
    friend CRocketLauncher;

public:
    CExplosiveRocket();
    ~CExplosiveRocket() override;
    IFactoryObject* _construct() override;

public:
    CExplosive* cast_explosive() override { return this; }
    CInventoryItem* cast_inventory_item() override { return this; }
    CAttachableItem* cast_attachable_item() override { return this; }
    CWeapon* cast_weapon() override { return nullptr; }
    CGameObject* cast_game_object() override { return this; }
    IDamageSource* cast_IDamageSource() override { return CExplosive::cast_IDamageSource(); }
    void on_activate_physic_shell() override;

public:
    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void OnH_A_Independent() override;
    void OnH_B_Independent(bool just_before_destroy) override;
    void UpdateCL() override;

    void Contact(const Fvector& pos, const Fvector& normal) override;

    void OnEvent(const GameEvent& event) override;

    void Hit(SHit* pHDS) override { inherited::Hit(pHDS); };
public:
    bool UsedAI_Locations() override { return inherited::UsedAI_Locations(); }
    void net_Export(NET_Packet& P) override { inherited::net_Export(P); }
    void save(NET_Packet& output_packet) override { inherited::save(output_packet); }
    void load(IReader& input_packet) override { inherited::load(input_packet); }
    bool net_SaveRelevant() override { return inherited::net_SaveRelevant(); }
    void OnH_A_Chield() override { inherited::OnH_A_Chield(); }
    void OnH_B_Chield() override { inherited::OnH_B_Chield(); }
#ifdef DEBUG
    void OnRender() override;
#endif
    void reinit() override;
    void reload(LPCSTR section) override;
    void activate_physic_shell() override;
    void setup_physic_shell() override;
    void create_physic_shell() override;

public:
    bool Useful() const override;
    bool IsTakenByReach() const override { return false; }

protected:
    bool use_parent_ai_locations() const override { return CAttachableItem::use_parent_ai_locations(); }
};
