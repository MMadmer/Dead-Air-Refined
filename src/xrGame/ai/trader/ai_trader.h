////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_trader.h
//	Created 	: 16.04.2003
//  Modified 	: 16.04.2003
//	Author		: Jim
//	Description : Trader class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "InventoryOwner.h"
#include "script_entity.h"
#include "HandsMount.h"
#include "sound_player.h"
#include "AI_PhraseDialogManager.h"
#include "entity_alive.h"
#include "GameObject.h"
#include "xrServerEntities/alife_space.h"
#include "xrServerEntities/inventory_space.h"
#include "xrEngine/Feel_Touch.h"

class CAttachmentOwner;
class CEntity;
class CPHSynchronize;
class CParticlesPlayer;
class CPhysicsShellHolder;
class CSE_Abstract;
class CScriptEntityAction;
struct GameEvent;
struct SHit;
namespace combat { class IWeaponMount; }
namespace combat { struct Line; }

class CInventoryItem;
class CArtefact;
class CMotionDef;
class CBlend;
class CSoundPlayer;
class CTraderAnimation;

class CAI_Trader : public CEntityAlive, public CInventoryOwner, public CScriptEntity, public CAI_PhraseDialogManager
{
protected:
    using inherited = CEntityAlive;

public:
    CAI_Trader();
    ~CAI_Trader() override;

    CAttachmentOwner* cast_attachment_owner() override { return this; }
    CInventoryOwner* cast_inventory_owner() override { return this; }
    CEntityAlive* cast_entity_alive() override { return this; }
    CEntity* cast_entity() override { return this; }
    CGameObject* cast_game_object() override { return this; }
    CPhysicsShellHolder* cast_physics_shell_holder() override { return this; }
    CParticlesPlayer* cast_particles_player() override { return this; }
    CScriptEntity* cast_script_entity() override { return this; }
    IFactoryObject* _construct() override;
    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Export(NET_Packet& P) override;
    void net_Destroy() override;

    void save(NET_Packet& output_packet) override;
    void load(IReader& input_packet) override;
    bool net_SaveRelevant() override { return inherited::net_SaveRelevant(); }
    void Die(IGameObject* who) override;
    virtual void Think();
    void HitSignal(float /**P**/, Fvector& /**local_dir**/, IGameObject* /**who**/, s16 /**element**/) override{};
    void HitImpulse(float /**P**/, Fvector& /**vWorldDir**/, Fvector& /**vLocalDir**/) override{};
    void Hit(SHit* pHDS) override { inherited::Hit(pHDS); }
    void UpdateCL() override;

    combat::IWeaponMount* weapon_mount() override { return &m_hands; }
    combat::Line line_of_fire(const Fvector& reach);
    bool may_fire() const { return true; }
    void g_WeaponBones(int& L, int& R1, int& R2) override;
    float ffGetFov() const override { return 150.f; }
    float ffGetRange() const override { return 30.f; }
    void OnEvent(const GameEvent& event) override;
    virtual void feel_touch_new(IGameObject* O);
    virtual void DropItemSendMessage(IGameObject* O);
    void shedule_Update(u32 dt) override;

    bool UsedAI_Locations() override;

    ///////////////////////////////////////////////////////////////////////
    u16 PHGetSyncItemsNumber() override { return inherited::PHGetSyncItemsNumber(); }
    CPHSynchronize* PHGetSyncItem(u16 item) override { return inherited::PHGetSyncItem(item); }
    ///////////////////////////////////////////////////////////////////////

    void reinit() override;
    void reload(LPCSTR section) override;

    poses::LayerId m_head_turn{};
    void LookAtActor();

    //игровое имя
    LPCSTR Name() const override { return CInventoryOwner::Name(); }
    bool can_attach(const CInventoryItem* inventory_item) const override;
    bool use_bolts() const override;
    void spawn_supplies() override;

    bool bfAssignSound(CScriptEntityAction* tpEntityAction) override;

    ALife::ERelationType tfGetRelationType(const CEntityAlive* tpEntityAlive) const override;

private:
    CSoundPlayer* m_sound_player;

public:
    IC CSoundPlayer& sound() const
    {
        VERIFY(m_sound_player);
        return (*m_sound_player);
    }
    bool unlimited_ammo() override { return false; };
    bool natural_weapon() const override { return false; }
    bool natural_detector() const override { return false; }
    bool AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const override;
    bool CanPutInSlot(PIItem item, u32 slot) override { return (slot == PDA_SLOT); }

    void begin_talk_with(const shared_str& dialog) override { SetFirstDialog(dialog); }
    bool say(pcstr sound) override;
    bool stop_saying() override;

private:
    CHandsMount<CAI_Trader> m_hands{*this};
    CTraderAnimation* AnimMan;

public:
    CTraderAnimation& animation() { return (*AnimMan); }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
