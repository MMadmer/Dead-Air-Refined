#include "StdAfx.h"
#include "hud_item_object.h"
#include "game_event.h"
#include "GameObject.h"
#include "inventory_item.h"
#include "xrServerEntities/inventory_space.h"
#include "xrServerEntities/xrServer_Object_Base.h"

CHudItemObject::CHudItemObject() {}
CHudItemObject::~CHudItemObject() {}
IFactoryObject* CHudItemObject::_construct()
{
    CInventoryItemObject::_construct();
    CHudItem::_construct();
    return (this);
}

void CHudItemObject::Load(LPCSTR section)
{
    CInventoryItemObject::Load(section);
    CHudItem::Load(section);
}

bool CHudItemObject::Action(u16 cmd, u32 flags)
{
    if (CInventoryItemObject::Action(cmd, flags))
        return (true);
    return (CHudItem::Action(cmd, flags));
}

void CHudItemObject::SwitchState(u32 S) { CHudItem::SwitchState(S); }
void CHudItemObject::OnStateSwitch(u32 S, u32 oldState) { CHudItem::OnStateSwitch(S, oldState); }
void CHudItemObject::OnMoveToRuck(const SInvItemPlace& prev)
{
    CInventoryItemObject::OnMoveToRuck(prev);
    CHudItem::OnMoveToRuck(prev);
}

void CHudItemObject::OnEvent(const GameEvent& event)
{
    CInventoryItemObject::OnEvent(event);
    CHudItem::OnEvent(event);
}

void CHudItemObject::OnH_A_Chield()
{
    CHudItem::OnH_A_Chield();
    CInventoryItemObject::OnH_A_Chield();
}

void CHudItemObject::OnH_B_Chield()
{
    CInventoryItemObject::OnH_B_Chield();
    CHudItem::OnH_B_Chield();
}

void CHudItemObject::OnH_B_Independent(bool just_before_destroy)
{
    CHudItem::OnH_B_Independent(just_before_destroy);
    CInventoryItemObject::OnH_B_Independent(just_before_destroy);
}

void CHudItemObject::OnH_A_Independent()
{
    CHudItem::OnH_A_Independent();
    CInventoryItemObject::OnH_A_Independent();
}

bool CHudItemObject::net_Spawn(CSE_Abstract* DC)
{
    return (CInventoryItemObject::net_Spawn(DC) && CHudItem::net_Spawn(DC));
}

void CHudItemObject::net_Destroy()
{
    CHudItem::net_Destroy();
    CInventoryItemObject::net_Destroy();
}

bool CHudItemObject::ActivateItem() { return (CHudItem::ActivateItem()); }
void CHudItemObject::DeactivateItem() { CHudItem::DeactivateItem(); }
void CHudItemObject::UpdateCL()
{
    CInventoryItemObject::UpdateCL();
    CHudItem::UpdateCL();
}

void CHudItemObject::renderable_Parts(SceneParts& parts)
{
    cast_hud_item()->UpdateXForm();
    if (ShownInWorld())
        CInventoryItemObject::renderable_Parts(parts);
}
