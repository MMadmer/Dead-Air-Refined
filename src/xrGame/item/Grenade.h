#pragma once
#include "item/Missile.h"
#include "item/Explosive.h"
#include "xrEngine/Feel_Touch.h"
#include "item/hud_item_object.h"
#include "xrEngine/ObjectRef.h"
#include "base/alife_space.h"

class CGameObject;
class CHudItem;
class CSE_Abstract;
struct GameEvent;
struct ItemBrief;
struct SHit;

class CGrenade : public CMissile, public CExplosive
{
    using inherited = CMissile;

public:
    CGrenade();
    ~CGrenade() override;

    void Load(LPCSTR section) override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;

    void OnH_B_Independent(bool just_before_destroy) override;
    void OnH_A_Independent() override;
    void OnH_A_Chield() override;
    void DiscardState() override;

    void OnEvent(const GameEvent& event) override;
    virtual bool DropGrenade(); // in this case if grenade state is eReady, it should Throw

    void OnAnimationEnd(u32 state) override;
    void OnStateSwitch(u32 state, u32 old_state) override;
    void UpdateCL() override;

    void Throw() override;
    void Destroy() override;

    bool Action(u16 cmd, u32 flags) override;
    bool Useful() const override;
    void State(u32 state, u32 old_state) override;

    void OnH_B_Chield() override { inherited::OnH_B_Chield(); }
    void Hit(SHit* pHDS) override;

    bool NeedToDestroyObject() const override;
    ALife::_TIME_ID TimePassedAfterIndependant() const override;

    void PutNextToSlot();

    void DeactivateItem() override;
    ItemBrief Brief() const override;

    void SendHiddenItem() override; // same as OnHiddenItem but for client... (sends message to a server)...
protected:
    ALife::_TIME_ID m_dwGrenadeRemoveTime;
    ALife::_TIME_ID m_dwGrenadeIndependencyTime;

protected:
    ESoundTypes m_eSoundCheckout;

private:
    float m_grenade_detonation_threshold_hit;
    bool m_thrown;

protected:
    void UpdateXForm() override { CMissile::UpdateXForm(); };
public:
    bool UsedAI_Locations() override;
    CExplosive* cast_explosive() override { return this; }
    CMissile* cast_missile() override { return this; }
    CGrenade* cast_grenade() override { return this; }
    CHudItem* cast_hud_item() override { return this; }
    CGameObject* cast_game_object() override { return this; }
    IDamageSource* cast_IDamageSource() override { return CExplosive::cast_IDamageSource(); }
    using destroy_callback = Delegate<void(CGrenade*)>;
    // Called as it goes off, while the object the callback belongs to is there.
    void set_destroy_callback(const destroy_callback& callback, const IGameObject* whose)
    {
        m_destroy_callback = callback;
        m_destroy_callback_of = handle_of(whose);
    }
private:
    destroy_callback m_destroy_callback;
    ObjectHandle m_destroy_callback_of;
};
