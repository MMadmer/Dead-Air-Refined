#pragma once

#include "item/inventory_item_object.h"
#include "item/HudItem.h"

class CSE_Abstract;
struct GameEvent;
struct SInvItemPlace;

class CHudItemObject : public CInventoryItemObject, public CHudItem
{
protected: //чтоб нельзя было вызвать на прямую
    CHudItemObject();
    virtual ~CHudItemObject();

public:
    virtual IFactoryObject* _construct() override;

public:
    virtual CHudItem* cast_hud_item() override { return this; }
public:
    virtual void Load(LPCSTR section) override;
    virtual bool Action(u16 cmd, u32 flags) override;
    virtual void SwitchState(u32 S) override;
    virtual void OnStateSwitch(u32 S, u32 oldState) override;
    virtual void OnEvent(const GameEvent& event) override;
    virtual void OnH_A_Chield() override;
    virtual void OnH_B_Chield() override;
    virtual void OnH_B_Independent(bool just_before_destroy) override;
    virtual void OnH_A_Independent() override;
    virtual bool net_Spawn(CSE_Abstract* DC) override;
    virtual void net_Destroy() override;
    virtual bool ActivateItem() override;
    virtual void DeactivateItem() override;
    virtual void UpdateCL() override;
    void renderable_Parts(SceneParts& parts) override;
    virtual void OnMoveToRuck(const SInvItemPlace& prev) override;

    virtual bool use_parent_ai_locations() const override
    {
        return CInventoryItemObject::use_parent_ai_locations() && (Device.dwFrame != dwXF_Frame);
    }
};
