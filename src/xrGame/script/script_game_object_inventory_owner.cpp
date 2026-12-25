////////////////////////////////////////////////////////////////////////////
// script_game_object_inventory_owner.сpp :	функции для inventory owner
//////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "object/script_game_object.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "base/xrMessages.h"
#include "object/character_info.h"
#include "level/GameTask.h"
#include "player/Actor.h"
#include "object/Level.h"
#include "interface/GameUI.h"
#include "level/restricted_object.h"
#include "xrScriptEngine/script_engine.hpp"
#include "item/attachable_item.h"
#include "object/relation_registry.h"
#include "creature/CustomMonster.h"
#include "player/ActorCondition.h"
#include "xrAICore/Navigation/level_graph.h"
#include "item/HudItem.h"
#include "interface/ui/UITalkWnd.h"
#include "item/Inventory.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "item/WeaponMagazined.h"
#include "creature/ai/stalker/ai_stalker.h"
#include "creature/agent_manager.h"
#include "creature/agent_member_manager.h"
#include "creature/stalker_animation_manager.h"
#include "player/CameraFirstEye.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "creature/ai/stalker/ai_stalker_impl.h"
#include "creature/smart_cover_object.h"
#include "creature/smart_cover.h"
#include "item/CustomDetector.h"
#include "creature/doors_manager.h"
#include "creature/doors_door.h"
#include "item/Torch.h"
#include "object/PhysicObject.h"
#include "player/hazard_sense.h"
//Alundaio
#include "item/upgrade_rules.h"
#include "item/inventory_item.h"
#include "item/CustomOutfit.h"
#include "item/ActorBackpack.h"
#include "item/Artefact.h"
#include "item/inventory_item_impl.h"
#include "base/inventory_space.h"
#include "base/ai_space.h"
#include "item/attachment_owner.h"
#include "object/condition/Vitals.h"
#include "creature/cover_point.h"
#include "object/Entity.h"
#include "base/factions.h"
#include "base/game_event.h"
#include "alife/game_news.h"
#include "alife/GameTaskDefs.h"
#include "item/item_list.h"
#include "creature/movement_manager.h"
#include "creature/object_handler.h"
#include "player/Adrenaline.h"
#include "player/Gait.h"
#include "item/HandsDirector.h"
#include "item/HandsHold.h"
#include "item/Weapon.h"
#include "base/xr_time.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/alife_space.h"
#include "base/character_definitions.h"
#include "base/character_info_defs.h"
#include "xrUICore/Windows/UIWindow.h"

//-Alundaio

bool CScriptGameObject::GiveInfoPortion(LPCSTR info_id)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return false;
    pInventoryOwner->TransferInfo(info_id, true);
    return true;
}

bool CScriptGameObject::DisableInfoPortion(LPCSTR info_id)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return false;
    pInventoryOwner->TransferInfo(info_id, false);
    return true;
}

void _AddIconedTalkMessage(pcstr text, pcstr texture_name, const Frect& tex_rect, pcstr templ_name)
{
    CGameUI* gameUi = CurrentGameUI();
    if (!gameUi)
        return;

    if (gameUi->TalkMenu->IsShown())
    {
        gameUi->TalkMenu->AddIconedMessage(
            text, texture_name, tex_rect, templ_name ? templ_name : "iconed_answer_item");
    }
}

void _AddIconedTalkMessage(LPCSTR caption, LPCSTR text, LPCSTR texture_name, LPCSTR templ_name)
{
    CGameUI* gameUi = CurrentGameUI();
    if (!gameUi)
        return;

    if (gameUi->TalkMenu->IsShown())
    {
        gameUi->TalkMenu->AddIconedMessage(
            caption, text, texture_name, templ_name ? templ_name : "iconed_answer_item");
    }
}

void CScriptGameObject::AddIconedTalkMessage(pcstr text, pcstr texture_name, Frect tex_rect, pcstr templ_name)
{
    _AddIconedTalkMessage(text, texture_name, tex_rect, templ_name);
}

void CScriptGameObject::AddIconedTalkMessage(LPCSTR caption, LPCSTR text, LPCSTR texture_name, LPCSTR templ_name)
{
    _AddIconedTalkMessage(caption, text, texture_name, templ_name);
}

void _give_news(LPCSTR caption, LPCSTR news, LPCSTR texture_name, int delay, int show_time, int type);

void CScriptGameObject::GiveGameNews(LPCSTR caption, LPCSTR news, LPCSTR texture_name, int delay, int show_time)
{
    GiveGameNews(caption, news, texture_name, delay, show_time, GAME_NEWS_DATA::eNews);
}

void CScriptGameObject::GiveGameNews(
    LPCSTR caption, LPCSTR news, LPCSTR texture_name, int delay, int show_time, int type)
{
    _give_news(caption, news, texture_name, delay, show_time, type);
}

void _give_news(LPCSTR caption, LPCSTR text, LPCSTR texture_name, int delay, int show_time, int type)
{
    GAME_NEWS_DATA news_data;
    news_data.m_type = (GAME_NEWS_DATA::eNewsType)type;
    news_data.news_caption = caption;
    news_data.news_text = text;
    if (show_time != 0)
        news_data.show_time = show_time; // override default

    VERIFY(xr_strlen(texture_name) > 0);

    news_data.texture_name = texture_name;

    if (delay == 0)
        Actor()->AddGameNews(std::move(news_data));
    else
        Actor()->AddGameNews_deffered(std::move(news_data), delay);
}

void CScriptGameObject::ClearGameNews() const
{
    Actor()->ClearGameNews();
}

bool CScriptGameObject::HasInfo(LPCSTR info_id)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return false;

    return pInventoryOwner->HasInfo(info_id);
}

// The time an info came is kept nowhere: the format of a save has no place for it.
xrTime CScriptGameObject::GetInfoTime(LPCSTR) { return xrTime(0); }

bool CScriptGameObject::DontHasInfo(LPCSTR info_id)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return true;

    return !pInventoryOwner->HasInfo(info_id);
}

bool CScriptGameObject::IsTalking()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return false;
    return pInventoryOwner->IsTalking();
}

void CScriptGameObject::StopTalk()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return;
    pInventoryOwner->StopTalk();
}

void CScriptGameObject::EnableTalk()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return;
    pInventoryOwner->EnableTalk();
}
void CScriptGameObject::DisableTalk()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return;
    pInventoryOwner->DisableTalk();
}

bool CScriptGameObject::IsTalkEnabled()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return false;
    return pInventoryOwner->IsTalkEnabled();
}

void CScriptGameObject::EnableTrade()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return;
    pInventoryOwner->EnableTrade();
}
void CScriptGameObject::DisableTrade()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return;
    pInventoryOwner->DisableTrade();
}
bool CScriptGameObject::IsTradeEnabled()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return false;
    return pInventoryOwner->IsTradeEnabled();
}

void CScriptGameObject::EnableInvUpgrade()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return;
    pInventoryOwner->EnableInvUpgrade();
}
void CScriptGameObject::DisableInvUpgrade()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return;
    pInventoryOwner->DisableInvUpgrade();
}
bool CScriptGameObject::IsInvUpgradeEnabled()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
        return false;
    return pInventoryOwner->IsInvUpgradeEnabled();
}

void CScriptGameObject::ForEachInventoryItems(const luabind::functor<void>& functor)
{
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(&object());
    if (!owner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::ForEachInventoryItems non-CInventoryOwner object !!!");
        return;
    }

    CInventory* pInv = &owner->inventory();
    TIItemContainer item_list;
    pInv->AddAvailableItems(item_list, true);

    TIItemContainer::iterator it;
    for (it = item_list.begin(); item_list.end() != it; ++it)
    {
        CGameObject* inv_go = smart_cast<CGameObject*>(*it);
        if (inv_go)
        {
            functor(inv_go->lua_game_object(), this);
        }
    }
}

// 1
void CScriptGameObject::IterateInventory(luabind::functor<bool> functor, luabind::object object)
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&this->object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::IterateInventory non-CInventoryOwner object !!!");
        return;
    }

    for (const PIItem item : inventory_owner->inventory().m_all)
    {
        if (functor(object, item->object().lua_game_object()) == true)
            return;
    }
}

#include "item/InventoryBox.h"
void CScriptGameObject::IterateInventoryBox(luabind::functor<bool> functor, luabind::object object)
{
    CInventoryBox* inventory_box = smart_cast<CInventoryBox*>(&this->object());
    if (!inventory_box)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::IterateInventoryBox non-CInventoryBox object !!!");
        return;
    }

    for (const PIItem item : inventory_box->Items())
    {
        if (functor(object, item->object().lua_game_object()) == true)
            return;
    }
}

void CScriptGameObject::MarkItemDropped(CScriptGameObject* item)
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::MarkItemDropped non-CInventoryOwner object !!!");
        return;
    }

    CInventoryItem* inventory_item = smart_cast<CInventoryItem*>(&item->object());
    if (!inventory_item)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::MarkItemDropped non-CInventoryItem object !!!");
        return;
    }

    inventory_item->SetDropManual(TRUE);
}

bool CScriptGameObject::MarkedDropped(CScriptGameObject* item)
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::MarkedDropped non-CInventoryOwner object !!!");
        return false;
    }

    CInventoryItem* inventory_item = smart_cast<CInventoryItem*>(&item->object());
    if (!inventory_item)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::MarkedDropped non-CInventoryItem object !!!");
        return false;
    }

    return (!!inventory_item->GetDropManual());
}

void CScriptGameObject::UnloadMagazine()
{
    CWeaponMagazined* weapon_magazined = smart_cast<CWeaponMagazined*>(&object());
    if (!weapon_magazined)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::UnloadMagazine non-CWeaponMagazined object !!!");
        return;
    }

    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(weapon_magazined->H_Parent());
    if (stalker && stalker->hammer_is_clutched())
        return;

    weapon_magazined->UnloadMagazine(false);
}
//

void CScriptGameObject::DropItem(CScriptGameObject* pItem)
{
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(&object());
    CInventoryItem* item = smart_cast<CInventoryItem*>(&pItem->object());
    if (!owner || !item)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::DropItem non-CInventoryOwner object !!!");
        return;
    }

    Level().Post({ GE_OWNERSHIP_REJECT, object().ID(), GameEvent::Release{ pItem->object().ID() } });
}

void CScriptGameObject::DropItemAndTeleport(CScriptGameObject* pItem, Fvector position)
{
    DropItem(pItem);

    Level().Post({ GE_CHANGE_POS, pItem->object().ID(), GameEvent::Place{ position } });
}

void CScriptGameObject::MakeItemActive(CScriptGameObject* pItem)
{
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(&object());
    CInventoryItem* item = smart_cast<CInventoryItem*>(&pItem->object());
    u16 slot = item->BaseSlot();

    CInventoryItem* item_in_slot = owner->inventory().ItemFromSlot(slot);

    if (item_in_slot)
    {
        Level().Post({ GEG_PLAYER_ITEM2RUCK, owner->object_id(), GameEvent::Object{ item_in_slot->object().ID() } });
    }
    Level().Post({ GEG_PLAYER_ITEM2SLOT, owner->object_id(), GameEvent::ItemToSlot{ item->object().ID(), slot } });

    Level().Post({ GEG_PLAYER_ACTIVATE_SLOT, owner->object_id(), GameEvent::Slot{ slot } });
}

//передаче вещи из своего инвентаря в инвентарь партнера
void CScriptGameObject::TransferItem(CScriptGameObject* pItem, CScriptGameObject* pForWho)
{
    if (!pItem || !pForWho)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "cannot transfer NULL item");
        return;
    }

    CInventoryItem* pIItem = smart_cast<CInventoryItem*>(&pItem->object());

    if (!pIItem)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Cannot transfer not CInventoryItem item");
        return;
    }

    // выбросить у себя
    Level().Post({ GE_TRADE_SELL, object().ID(), GameEvent::Release{ pIItem->object().ID() } });

    // отдать партнеру
    Level().Post({ GE_TRADE_BUY, pForWho->object().ID(), GameEvent::Object{ pIItem->object().ID() } });
}

u32 CScriptGameObject::Money()
{
    CInventoryOwner* pOurOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pOurOwner)
        return 0;
    return pOurOwner->get_money();
}

void CScriptGameObject::TransferMoney(u32 money, CScriptGameObject* pForWho)
{
    if (!pForWho)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "cannot transfer money for NULL object");
        return;
    }
    CInventoryOwner* pOurOwner = smart_cast<CInventoryOwner*>(&object());
    VERIFY(pOurOwner);
    CInventoryOwner* pOtherOwner = smart_cast<CInventoryOwner*>(&pForWho->object());
    VERIFY(pOtherOwner);
    if (!pOurOwner || !pOtherOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "transfer money: one of the objects is not an inventory owner");
        return;
    }

    if (pOurOwner->get_money() < money)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "Character does not have enough money");
        return;
    }

    pOurOwner->set_money(pOurOwner->get_money() - money, true);
    pOtherOwner->set_money(pOtherOwner->get_money() + money, true);
}

void CScriptGameObject::GiveMoney(u32 money)
{
    CInventoryOwner* pOurOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pOurOwner)
        return;

    pOurOwner->set_money(pOurOwner->get_money() + money, true);
}
//////////////////////////////////////////////////////////////////////////

int CScriptGameObject::GetGoodwill(CScriptGameObject* pToWho)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "GetGoodwill available only for InventoryOwner");
        return 0;
    }
    return RELATION_REGISTRY().GetGoodwill(pInventoryOwner->object_id(), pToWho->object().ID());
}

void CScriptGameObject::SetGoodwill(int goodwill, CScriptGameObject* pWhoToSet)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "SetGoodwill available only for InventoryOwner");
        return;
    }
    RELATION_REGISTRY().SetGoodwill(pInventoryOwner->object_id(), pWhoToSet->object().ID(), goodwill);
}

void CScriptGameObject::ForceSetGoodwill(int goodwill, CScriptGameObject* pWhoToSet)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "ForceSetGoodwill available only for InventoryOwner");
        return;
    }
    RELATION_REGISTRY().ForceSetGoodwill(pInventoryOwner->object_id(), pWhoToSet->object().ID(), goodwill);
}

void CScriptGameObject::ChangeGoodwill(int delta_goodwill, CScriptGameObject* pWhoToSet)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "ChangeGoodwill available only for InventoryOwner");
        return;
    }
    RELATION_REGISTRY().ChangeGoodwill(pInventoryOwner->object_id(), pWhoToSet->object().ID(), delta_goodwill);
}

//////////////////////////////////////////////////////////////////////////

void CScriptGameObject::SetRelation(ALife::ERelationType relation, CScriptGameObject* pWhoToSet)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "SetRelation available only for InventoryOwner");
        return;
    }

    CInventoryOwner* pOthersInventoryOwner = smart_cast<CInventoryOwner*>(&pWhoToSet->object());
    VERIFY(pOthersInventoryOwner);
    if (!pOthersInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "SetRelation available only for InventoryOwner");
        return;
    }
    RELATION_REGISTRY().SetRelationType(pInventoryOwner, pOthersInventoryOwner, relation);
}

float CScriptGameObject::GetSympathy()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "GetSympathy available only for InventoryOwner");
        return 0.0f;
    }
    return pInventoryOwner->Sympathy();
}

void CScriptGameObject::SetSympathy(float sympathy)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "SetSympathy available only for InventoryOwner");
        return;
    }
    pInventoryOwner->CharacterInfo().SetSympathy(sympathy);
}

int CScriptGameObject::GetCommunityGoodwill_obj(LPCSTR community)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "GetCommunityGoodwill available only for InventoryOwner");
        return 0;
    }
    CHARACTER_COMMUNITY c;
    c.set(community);

    return RELATION_REGISTRY().GetCommunityGoodwill(c.index(), pInventoryOwner->object_id());
}

void CScriptGameObject::SetCommunityGoodwill_obj(LPCSTR community, int goodwill)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "SetCommunityGoodwill available only for InventoryOwner");
        return;
    }
    CHARACTER_COMMUNITY c;
    c.set(community);

    RELATION_REGISTRY().SetCommunityGoodwill(c.index(), pInventoryOwner->object_id(), goodwill);
}

//////////////////////////////////////////////////////////////////////////

int CScriptGameObject::GetAttitude(CScriptGameObject* pToWho)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
	if (!pInventoryOwner)
	{
		GEnv.ScriptEngine->script_log(LuaMessageType::Error, "GetAttitude available only for InventoryOwner");
		return 0;
	}
    CInventoryOwner* pOthersInventoryOwner = smart_cast<CInventoryOwner*>(&pToWho->object());
    VERIFY(pOthersInventoryOwner);
    return RELATION_REGISTRY().GetAttitude(pInventoryOwner, pOthersInventoryOwner);
}

//////////////////////////////////////////////////////////////////////////

LPCSTR CScriptGameObject::ProfileName()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "ProfileName available only for InventoryOwner");
        return nullptr;
    }

    shared_str profile_id = pInventoryOwner->CharacterInfo().Profile();
    if (!profile_id || !profile_id.size())
        return nullptr;
    else
        return profile_id.c_str();
}

LPCSTR CScriptGameObject::CharacterName()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CharacterName available only for InventoryOwner");
        return nullptr;
    }
    return pInventoryOwner->Name();
}

void CScriptGameObject::SetCharacterName(LPCSTR name)
{
    CInventoryOwner* inventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!inventoryOwner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "SetCharacterName available only for InventoryOwner");
        return;
    }

    inventoryOwner->SetName(name);
}

LPCSTR CScriptGameObject::CharacterIcon()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CharacterIconName available only for InventoryOwner");
        return nullptr;
    }
    return pInventoryOwner->IconName();
}

int CScriptGameObject::CharacterRank()
{
    // rank support for monster
    CBaseMonster* monster = smart_cast<CBaseMonster*>(&object());
    if (!monster)
    {
        CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
        if (!pInventoryOwner)
        {
            GEnv.ScriptEngine->script_log(
                LuaMessageType::Error, "CharacterRank available only for InventoryOwner and BaseMonster");
            return 0;
        }
        return pInventoryOwner->Rank();
    }
    return monster->Rank();
}
void CScriptGameObject::SetCharacterRank(int char_rank)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "SetCharacterRank available only for InventoryOwner");
        return;
    }
    return pInventoryOwner->SetRank(char_rank);
}

void CScriptGameObject::ChangeCharacterRank(int char_rank)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "ChangeCharacterRank available only for InventoryOwner");
        return;
    }
    return pInventoryOwner->ChangeRank(char_rank);
}

int CScriptGameObject::CharacterReputation()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CharacterReputation available only for InventoryOwner");
        return 0;
    }
    return pInventoryOwner->Reputation();
}

void CScriptGameObject::ChangeCharacterReputation(int char_rep)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "ChangeCharacterReputation available only for InventoryOwner");
        return;
    }
    pInventoryOwner->ChangeReputation(char_rep);
}

void CScriptGameObject::SetCharacterReputation(int char_rep)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "SetCharacterReputation available only for InventoryOwner");
        return;
    }
    pInventoryOwner->SetReputation(char_rep);
}

LPCSTR CScriptGameObject::CharacterCommunity()
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CharacterCommunity available only for InventoryOwner");
        return nullptr;
    }
    return pInventoryOwner->CharacterInfo().Community().id().c_str();
}

void CScriptGameObject::SetCharacterCommunity(LPCSTR comm, int squad, int group)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    CEntity* entity = smart_cast<CEntity*>(&object());

    if (!pInventoryOwner || !entity)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "SetCharacterCommunity available only for InventoryOwner");
        return;
    }

    CHARACTER_COMMUNITY community;
    community.set(comm);
    if (community.index() == NO_COMMUNITY_INDEX)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "SetCharacterCommunity can't set %s for %s", comm, Name());
        return;
    }

    pInventoryOwner->SetCommunity(community.index());
    entity->ChangeTeam(community.team(), squad, group);
}

LPCSTR CScriptGameObject::sound_voice_prefix() const
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());
    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "sound_voice_prefix available only for InventoryOwner");
        return nullptr;
    }

    return pInventoryOwner->Character().voice.c_str();
}

#include "level/GametaskManager.h"
ETaskState CScriptGameObject::GetGameTaskState(LPCSTR task_id, TASK_OBJECTIVE_ID objective_id)
{
    shared_str shared_name = task_id;
    CGameTask* t = Level().GameTaskManager().HasGameTask(shared_name, true);

    if (!t)
        return eTaskStateDummy;
    if (objective_id >= t->GetObjectivesCount())
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "wrong objective num", task_id);
        return eTaskStateDummy;
    }
    return t->ObjectiveState(objective_id);
}

void CScriptGameObject::SetGameTaskState(ETaskState state, LPCSTR task_id, TASK_OBJECTIVE_ID objective_id)
{
    shared_str shared_name = task_id;

    // Repeat the manager's own lookup just to keep a bad objective id from reaching the
    // objectives vector, where it would be an out of bounds write. Missing task is left to
    // the manager, it reports that case itself.
    CGameTask* t = Level().GameTaskManager().HasGameTask(shared_name, objective_id != ROOT_TASK_OBJECTIVE);
    if (t && objective_id >= t->GetObjectivesCount())
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "set_task_state: wrong objective num for task [%s]", task_id);
        return;
    }

    Level().GameTaskManager().SetTaskState(shared_name, state, objective_id);
}

//////////////////////////////////////////////////////////////////////////

void CScriptGameObject::SwitchToTrade()
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
        return;

    //только если находимся в режиме single
    CGameUI* gameUi = CurrentGameUI();
    if (!gameUi)
        return;

    if (gameUi->TalkMenu->IsShown())
    {
        gameUi->TalkMenu->SwitchToTrade();
    }
}

void CScriptGameObject::SwitchToUpgrade()
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
        return;

    //только если находимся в режиме single
    CGameUI* gameUi = CurrentGameUI();
    if (!gameUi)
        return;

    if (gameUi->TalkMenu->IsShown())
    {
        gameUi->TalkMenu->SwitchToUpgrade();
    }
}

void CScriptGameObject::SwitchToTalk() { R_ASSERT("switch_to_talk called ;)"); }
void CScriptGameObject::AllowBreakTalkDialog(bool b)
{
    CInventoryOwner* inv_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inv_owner)
        return;
    inv_owner->bDisableBreakDialog = !b;
}

void CScriptGameObject::RunTalkDialog(CScriptGameObject* pToWho, bool disable_break)
{
    CActor* pActor = smart_cast<CActor*>(&object());

    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "RunTalkDialog applicable only for actor");
        return;
    }

    CInventoryOwner* pPartner = smart_cast<CInventoryOwner*>(&pToWho->object());
    VERIFY(pPartner);
    pActor->RunTalkDialog(pPartner, disable_break);
}

void CScriptGameObject::ActorLookAtPoint(Fvector point)
{
    CCameraBase* c = Actor()->cam_FirstEye();
    CCameraFirstEye* cf = smart_cast<CCameraFirstEye*>(c);
    cf->LookAtPoint(point);
}

//////////////////////////////////////////////////////////////////////////

void construct_restriction_vector(shared_str restrictions, xr_vector<ALife::_OBJECT_ID>& result)
{
    result.clear();
    string64 temp;
    u32 n = _GetItemCount(restrictions.c_str());
    for (u32 i = 0; i < n; ++i)
    {
        IGameObject* object = Level().Objects.FindObjectByName(_GetItem(restrictions.c_str(), i, temp));
        if (!object)
            continue;
        result.push_back(object->ID());
    }
}

void CScriptGameObject::add_restrictions(LPCSTR out, LPCSTR in)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CRestrictedObject : cannot access class member add_restrictions!");
        return;
    }

    monster->movement().restrictions().add_restrictions(out, in);
}

void CScriptGameObject::remove_restrictions(LPCSTR out, LPCSTR in)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CRestrictedObject : cannot access class member remove_restrictions!");
        return;
    }

    monster->movement().restrictions().remove_restrictions(out, in);
}

void CScriptGameObject::remove_all_restrictions()
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CRestrictedObject : cannot access class member remove_all_restrictions!");
        return;
    }

    monster->movement().restrictions().remove_all_restrictions();
}

LPCSTR CScriptGameObject::in_restrictions()
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CRestrictedObject : cannot access class member in_restrictions!");
        return ("");
    }
    return (monster->movement().restrictions().in_restrictions().c_str());
}

LPCSTR CScriptGameObject::out_restrictions()
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CRestrictedObject : cannot access class member out_restrictions!");
        return ("");
    }
    return (monster->movement().restrictions().out_restrictions().c_str());
}

LPCSTR CScriptGameObject::base_in_restrictions()
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CRestrictedObject : cannot access class member base_in_restrictions!");
        return ("");
    }
    return (monster->movement().restrictions().base_in_restrictions().c_str());
}

LPCSTR CScriptGameObject::base_out_restrictions()
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CRestrictedObject : cannot access class member base_out_restrictions!");
        return ("");
    }
    return (monster->movement().restrictions().base_out_restrictions().c_str());
}

bool CScriptGameObject::accessible_position(const Fvector& position)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CRestrictedObject : cannot access class member accessible!");
        return false;
    }
    return (monster->movement().restrictions().accessible(position));
}

bool CScriptGameObject::accessible_vertex_id(u32 level_vertex_id)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CRestrictedObject : cannot access class member accessible!");
        return false;
    }
    if (!ai().level_graph().valid_vertex_id(level_vertex_id))
        return false;
    THROW2(ai().level_graph().valid_vertex_id(level_vertex_id),
        "Cannot check if level vertex id is accessible, because it is invalid");
    return (monster->movement().restrictions().accessible(level_vertex_id));
}

u32 CScriptGameObject::accessible_nearest(const Fvector& position, Fvector& result)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CRestrictedObject : cannot access class member accessible!");
        return (u32(-1));
    }
    if (monster->movement().restrictions().accessible(position))
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
            "CRestrictedObject : you use accessible_nearest when position is already accessible!");
        return (u32(-1));
    }
    return (monster->movement().restrictions().accessible_nearest(position, result));
}

void CScriptGameObject::enable_attachable_item(bool value)
{
    CAttachableItem* attachable_item = smart_cast<CAttachableItem*>(&object());
    if (!attachable_item)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAttachableItem : cannot access class member enable_attachable_item!");
        return;
    }
    attachable_item->enable(value);
}

bool CScriptGameObject::attachable_item_enabled() const
{
    CAttachableItem* attachable_item = smart_cast<CAttachableItem*>(&object());
    if (!attachable_item)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAttachableItem : cannot access class member attachable_item_enabled!");
        return false;
    }
    return (attachable_item->enabled());
}

void CScriptGameObject::enable_night_vision(bool value)
{
    if (CActor* actor = smart_cast<CActor*>(&object()))
    {
        actor->SwitchNightVision(value);
        return;
    }

    CTorch* torch = smart_cast<CTorch*>(&object());
    if (!torch)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CActor or CTorch : cannot access class member enable_night_vision!");
        return;
    }
    torch->SwitchNightVision(value);
}

bool CScriptGameObject::night_vision_enabled() const
{
    if (CActor* actor = smart_cast<CActor*>(&object()))
        return actor->GetNightVisionStatus();

    CTorch* torch = smart_cast<CTorch*>(&object());
    if (!torch)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CActor or CTorch : cannot access class member night_vision_enabled!");
        return false;
    }
    return (torch->GetNightVisionStatus());
}

void CScriptGameObject::enable_torch(bool value)
{
    CTorch* torch = smart_cast<CTorch*>(&object());
    if (!torch)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CTorch : cannot access class member enable_torch!");
        return;
    }
    torch->Switch(value);
}

static CTorch* get_torch(CScriptGameObject& script_object, LPCSTR member)
{
    CTorch* torch = smart_cast<CTorch*>(&script_object.object());
    if (!torch)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CTorch : cannot access class member %s!", member);

    return torch;
}

void CScriptGameObject::enable_torch2(bool value)
{
    if (CTorch* torch = get_torch(*this, "enable_torch2"))
        torch->Switch2(value);
}

void CScriptGameObject::torch_switch_spot(bool value)
{
    if (CTorch* torch = get_torch(*this, "torch_switch_spot"))
        torch->SetTorchSpot(value);
}

void CScriptGameObject::torch_set_radius(float value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_radius"))
        torch->SetTorchRadius(value);
}

void CScriptGameObject::torch_set_range(float value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_range"))
        torch->SetTorchRange(value);
}

void CScriptGameObject::torch_set_inertion(float value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_inertion"))
        torch->SetTorchInertion(value);
}

void CScriptGameObject::torch_set_color_r(float value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_color_r"))
        torch->SetTorchColorR(value);
}

void CScriptGameObject::torch_set_color_g(float value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_color_g"))
        torch->SetTorchColorG(value);
}

void CScriptGameObject::torch_set_color_b(float value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_color_b"))
        torch->SetTorchColorB(value);
}

void CScriptGameObject::torch_set_color_a(float value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_color_a"))
        torch->SetTorchColorA(value);
}

void CScriptGameObject::torch_set_offset_x(float value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_offset_x"))
        torch->SetTorchOffsetX(value);
}

void CScriptGameObject::torch_set_offset_y(float value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_offset_y"))
        torch->SetTorchOffsetY(value);
}

void CScriptGameObject::torch_set_offset_z(float value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_offset_z"))
        torch->SetTorchOffsetZ(value);
}

void CScriptGameObject::torch_set_animation(LPCSTR value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_animation"))
        torch->SetTorchAnimation(value);
}

void CScriptGameObject::torch_set_texture(LPCSTR value)
{
    if (CTorch* torch = get_torch(*this, "torch_set_texture"))
        torch->SetTorchTexture(value);
}

void CScriptGameObject::torch2_set_radius(float value)
{
    if (CTorch* torch = get_torch(*this, "torch2_set_radius"))
        torch->SetTorch2Radius(value);
}

void CScriptGameObject::torch2_set_range(float value)
{
    if (CTorch* torch = get_torch(*this, "torch2_set_range"))
        torch->SetTorch2Range(value);
}

void CScriptGameObject::torch2_set_color_r(float value)
{
    if (CTorch* torch = get_torch(*this, "torch2_set_color_r"))
        torch->SetTorch2ColorR(value);
}

void CScriptGameObject::torch2_set_color_g(float value)
{
    if (CTorch* torch = get_torch(*this, "torch2_set_color_g"))
        torch->SetTorch2ColorG(value);
}

void CScriptGameObject::torch2_set_color_b(float value)
{
    if (CTorch* torch = get_torch(*this, "torch2_set_color_b"))
        torch->SetTorch2ColorB(value);
}

void CScriptGameObject::torch2_set_color_a(float value)
{
    if (CTorch* torch = get_torch(*this, "torch2_set_color_a"))
        torch->SetTorch2ColorA(value);
}

void CScriptGameObject::torch2_set_offset_x(float value)
{
    if (CTorch* torch = get_torch(*this, "torch2_set_offset_x"))
        torch->SetTorch2OffsetX(value);
}

void CScriptGameObject::torch2_set_offset_y(float value)
{
    if (CTorch* torch = get_torch(*this, "torch2_set_offset_y"))
        torch->SetTorch2OffsetY(value);
}

void CScriptGameObject::torch2_set_offset_z(float value)
{
    if (CTorch* torch = get_torch(*this, "torch2_set_offset_z"))
        torch->SetTorch2OffsetZ(value);
}

bool CScriptGameObject::torch_enabled() const
{
    CTorch* torch = smart_cast<CTorch*>(&object());
    if (!torch)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CTorch : cannot access class member torch_enabled!");
        return false;
    }
    return (torch->torch_active());
}

void CScriptGameObject::kick_enable(bool value)
{
    CActor* actor = smart_cast<CActor*>(&object());
    if (!actor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CActor : cannot access class member kick_enable!");
        return;
    }

    actor->SetKicks(value);
}

void CScriptGameObject::attachable_item_load_attach(LPCSTR section)
{
    CAttachableItem* attachable_item = smart_cast<CAttachableItem*>(&object());
    if (!attachable_item)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAttachableItem : cannot access class member attachable_item_load_attach!");
        return;
    }
    attachable_item->load_attach_position(section);

    if (attachable_item->object().H_Parent())
    { // reattach
        CAttachmentOwner* AO = smart_cast<CAttachmentOwner*>(attachable_item->object().H_Parent());
        if (AO)
            AO->reattach_items();
    }
}

void CScriptGameObject::RestoreWeapon()
{
    if (const CActor* const actor = Actor(); actor && actor->g_Alive())
        player_hands()->open_slots(hands::Owner::Script, hands::every_slot);
}

void CScriptGameObject::HideWeapon()
{
    if (const CActor* const actor = Actor(); actor && actor->g_Alive())
        player_hands()->ask({.owner = hands::Owner::Script, .hands = hands::None});
}

void CScriptGameObject::HideDetector(bool fast, u16 slot)
{
    CActor* actor = Actor();
    if (!actor)
        return;

    CInventoryItem* item = actor->inventory().ItemFromSlot(slot);
    if (CCustomDetector* detector = smart_cast<CCustomDetector*>(item))
        detector->HideDetector(fast);
}

void CScriptGameObject::RestoreDetector(bool fast, u16 slot)
{
    CActor* actor = Actor();
    if (!actor)
        return;

    CInventoryItem* item = actor->inventory().ItemFromSlot(slot);
    if (CCustomDetector* detector = smart_cast<CCustomDetector*>(item))
        detector->ShowDetector(fast);
}

bool CScriptGameObject::WeaponIsScopeTexture()
{
    CWeapon* weapon = smart_cast<CWeapon*>(&object());
    if (!weapon)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CWeapon : cannot access class member WeaponIsScopeTexture!");
        return false;
    }

    return !!weapon->ZoomTexture();
}

int CScriptGameObject::Weapon_GrenadeLauncher_Status()
{
    CWeapon* weapon = smart_cast<CWeapon*>(&object());
    if (!weapon)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CWeapon : cannot access class member Weapon_GrenadeLauncher_Status!");
        return false;
    }
    return (int)weapon->get_GrenadeLauncherStatus();
}

int CScriptGameObject::Weapon_Scope_Status()
{
    CWeapon* weapon = smart_cast<CWeapon*>(&object());
    if (!weapon)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CWeapon : cannot access class member Weapon_Scope_Status!");
        return false;
    }
    return (int)weapon->get_ScopeStatus();
}

int CScriptGameObject::Weapon_Silencer_Status()
{
    CWeapon* weapon = smart_cast<CWeapon*>(&object());
    if (!weapon)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CWeapon : cannot access class member Weapon_Silencer_Status!");
        return false;
    }
    return (int)weapon->get_SilencerStatus();
}

bool CScriptGameObject::Weapon_IsGrenadeLauncherAttached()
{
    CWeapon* weapon = smart_cast<CWeapon*>(&object());
    if (!weapon)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CWeapon : cannot access class member Weapon_IsGrenadeLauncherAttached!");
        return false;
    }
    return weapon->IsGrenadeLauncherAttached();
}

bool CScriptGameObject::Weapon_IsScopeAttached()
{
    CWeapon* weapon = smart_cast<CWeapon*>(&object());
    if (!weapon)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CWeapon : cannot access class member Weapon_IsScopeAttached!");
        return false;
    }
    return weapon->IsScopeAttached();
}

bool CScriptGameObject::Weapon_IsSilencerAttached()
{
    CWeapon* weapon = smart_cast<CWeapon*>(&object());
    if (!weapon)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CWeapon : cannot access class member Weapon_IsSilencerAttached!");
        return false;
    }
    return weapon->IsSilencerAttached();
}

void CScriptGameObject::AllowSprint(bool b) { Actor()->SetCantRunState(!b); }
int CScriptGameObject::animation_slot() const
{
    CHudItem* hud_item = smart_cast<CHudItem*>(&object());
    if (!hud_item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CHudItem : cannot access class member animation_slot!");
        return (u32(-1));
    }
    return (hud_item->animation_slot());
}

CScriptGameObject* CScriptGameObject::active_detector() const
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member active_detector!");
        return (nullptr);
    }

    CInventoryItem* result = inventory_owner->inventory().ItemFromSlot(DETECTOR_SLOT);
    if (result)
    {
        CCustomDetector* detector = smart_cast<CCustomDetector*>(result);
        VERIFY(detector);
        return (detector->IsWorking() ? result->object().lua_game_object() : nullptr);
    }
    return (nullptr);
}

CScriptGameObject* CScriptGameObject::item_in_slot(u32 slot_id) const
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member item_in_slot!");
        return (nullptr);
    }

    CInventoryItem* result = inventory_owner->inventory().ItemFromSlot((u16)slot_id);
    return (result ? result->object().lua_game_object() : nullptr);
}

void CScriptGameObject::GiveTaskToActor(CGameTask* t, u32 dt, bool bCheckExisting, u32 t_timer)
{
    Level().GameTaskManager().GiveGameTaskToActor(t, dt, bCheckExisting, t_timer);
}

CGameTask* CScriptGameObject::GetTask(LPCSTR id, bool only_inprocess)
{
    return Level().GameTaskManager().HasGameTask(id, only_inprocess);
}

void CScriptGameObject::SetActiveTask(CGameTask* t)
{
    VERIFY(t);
    Level().GameTaskManager().SetActiveTask(t);
}

bool CScriptGameObject::IsActiveTask(CGameTask* t)
{
    VERIFY(t);

    const auto t1 = Level().GameTaskManager().ActiveTask(eTaskTypeStoryline);
    const auto t2 = Level().GameTaskManager().ActiveTask(eTaskTypeAdditional);
    const auto t3 = Level().GameTaskManager().ActiveTask(eTaskTypeInsignificant);

    return t == t1 || t == t2 || t == t3;
}

u32 CScriptGameObject::active_slot()
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member active_slot!");
        return (0);
    }
    return inventory_owner->inventory().GetActiveSlot();
}

void CScriptGameObject::activate_slot(u32 slot_id)
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member activate_slot!");
        return;
    }
    inventory_owner->inventory().Activate((u16)slot_id);
}

void CScriptGameObject::enable_movement(bool enable)
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CCustomMonster : cannot access class member movement_enabled!");
        return;
    }

    monster->movement().enable_movement(enable);
}

bool CScriptGameObject::movement_enabled()
{
    CCustomMonster* monster = smart_cast<CCustomMonster*>(&object());
    if (!monster)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CCustomMonster : cannot access class member movement_enabled!");
        return false;
    }

    return (monster->movement().enabled());
}

bool CScriptGameObject::can_throw_grenades() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member can_throw_grenades!");
        return false;
    }

    return (stalker->can_throw_grenades());
}

void CScriptGameObject::can_throw_grenades(bool can_throw_grenades)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member can_throw_grenades!");
        return;
    }

    stalker->can_throw_grenades(can_throw_grenades);
}

u32 CScriptGameObject::throw_time_interval() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member throw_time_interval!");
        return (0);
    }

    return (stalker->throw_time_interval());
}

void CScriptGameObject::throw_time_interval(u32 throw_time_interval)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member throw_time_interval!");
        return;
    }

    stalker->throw_time_interval(throw_time_interval);
}

u32 CScriptGameObject::group_throw_time_interval() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member group_throw_time_interval!");
        return (0);
    }

    return (stalker->agent_manager().member().throw_time_interval());
}

void CScriptGameObject::group_throw_time_interval(u32 throw_time_interval)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member group_throw_time_interval!");
        return;
    }

    stalker->agent_manager().member().throw_time_interval(throw_time_interval);
}

void CScriptGameObject::aim_time(CScriptGameObject* weapon, u32 aim_time)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member aim_time!");
        return;
    }

    CWeapon* weapon_ = smart_cast<CWeapon*>(&weapon->object());
    if (!weapon_)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member aim_time (not a weapon passed)!");
        return;
    }

    stalker->aim_time(*weapon_, aim_time);
}

u32 CScriptGameObject::aim_time(CScriptGameObject* weapon)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member aim_time!");
        return (u32(-1));
    }

    CWeapon* weapon_ = smart_cast<CWeapon*>(&weapon->object());
    if (!weapon_)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member aim_time (not a weapon passed)!");
        return (u32(-1));
    }

    return (stalker->aim_time(*weapon_));
}

void CScriptGameObject::special_danger_move(bool value)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member special_danger_move!");
        return;
    }

    stalker->animation().special_danger_move(value);
}

bool CScriptGameObject::special_danger_move()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member special_danger_move!");
        return false;
    }

    return (stalker->animation().special_danger_move());
}

void CScriptGameObject::sniper_update_rate(bool value)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member sniper_update_rate!");
        return;
    }

    stalker->sniper_update_rate(value);
}

bool CScriptGameObject::sniper_update_rate() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member sniper_update_rate!");
        return false;
    }

    return (stalker->sniper_update_rate());
}

void CScriptGameObject::sniper_fire_mode(bool value)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member sniper_fire_mode!");
        return;
    }

    stalker->sniper_fire_mode(value);
}

bool CScriptGameObject::sniper_fire_mode() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member sniper_fire_mode!");
        return false;
    }

    return (stalker->sniper_fire_mode());
}

void CScriptGameObject::aim_bone_id(LPCSTR bone_id)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member aim_bone_id!");
        return;
    }

    stalker->aim_bone_id(bone_id);
}

LPCSTR CScriptGameObject::aim_bone_id() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CAI_Stalker : cannot access class member aim_bone_id!");
        return nullptr;
    }

    return (stalker->aim_bone_id().c_str());
}

void CScriptGameObject::register_in_combat()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member register_in_combat!");
        return;
    }

    stalker->agent_manager().member().register_in_combat(stalker);
}

void CScriptGameObject::unregister_in_combat()
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member unregister_in_combat!");
        return;
    }

    stalker->agent_manager().member().unregister_in_combat(stalker);
}

// A pointer for the same reason as best_cover: a vector luabind no longer holds came in as a null reference.
CCoverPoint const* CScriptGameObject::find_best_cover(const Fvector* position_to_cover_from)
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member find_best_cover!");
        return (nullptr);
    }
    if (!position_to_cover_from)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : find_best_cover without a position [%s]!", object().cName().c_str());
        return (nullptr);
    }
    if (!stalker->m_ce_best)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : find_best_cover on a destroyed object [%s]!", object().cName().c_str());
        return (nullptr);
    }

    return (stalker->find_best_cover(*position_to_cover_from));
}

bool CScriptGameObject::suitable_smart_cover(CScriptGameObject* object)
{
    if (!object)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker::suitable_smart_cover null smart cover specified!");
        return false;
    }

    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&this->object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member suitable_smart_cover!");
        return false;
    }

    smart_cover::object const* const smart_object = smart_cast<smart_cover::object const*>(&object->object());
    if (!smart_object)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : suitable_smart_cover: passed non-smart_cover object!");
        return false;
    }

    smart_cover::cover const* const cover = smart_object->get_cover();
    if (!cover)
        return false;

    if (!cover->can_fire())
        return true;

    CInventoryItem const* inventory_item = stalker->inventory().ActiveItem();
    if (inventory_item)
        return (inventory_item->BaseSlot() == INV_SLOT_3);

    CInventoryItem const* best_weapon = stalker->best_weapon();
    if (!best_weapon)
        return false;

    return (best_weapon->BaseSlot() == INV_SLOT_3);
}

void CScriptGameObject::take_items_enabled(bool const value)
{
    CAI_Stalker* const stalker = smart_cast<CAI_Stalker*>(&this->object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member take_items_enabled!");
        return;
    }

    stalker->take_items_enabled(value);
}

bool CScriptGameObject::take_items_enabled() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&this->object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member take_items_enabled!");
        return false;
    }

    return (stalker->take_items_enabled());
}

void CScriptGameObject::SetPlayShHdRldSounds(bool val)
{
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(&object());
    if (!owner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CInventoryOwner : cannot access class member SetPlayShHdRldSounds!");
        return;
    }
    owner->SetPlayShHdRldSounds(val);
}

void CScriptGameObject::death_sound_enabled(bool const value)
{
    CAI_Stalker* const stalker = smart_cast<CAI_Stalker*>(&this->object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member death_sound_enabled!");
        return;
    }

    stalker->death_sound_enabled(value);
}

bool CScriptGameObject::death_sound_enabled() const
{
    CAI_Stalker* stalker = smart_cast<CAI_Stalker*>(&this->object());
    if (!stalker)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CAI_Stalker : cannot access class member death_sound_enabled!");
        return false;
    }

    return (stalker->death_sound_enabled());
}

namespace
{
CPhysicObject* thing_with_door(CGameObject& object, pcstr function)
{
    CPhysicObject* const thing = smart_cast<CPhysicObject*>(&object);
    if (!thing)
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CPhysicObject : cannot access class member %s! [%s] is no physic object",
            function, object.cName().c_str());
    return thing;
}

// What a script tells of a door makes it one, whether it was registered before or not.
doors::door* told_door(CGameObject& object, pcstr function)
{
    CPhysicObject* const thing = thing_with_door(object, function);
    return thing ? thing->register_door() : nullptr;
}

doors::door const* asked_door(CGameObject& object, pcstr function)
{
    CPhysicObject const* const thing = thing_with_door(object, function);
    return thing ? thing->door() : nullptr;
}
} // namespace

void CScriptGameObject::register_door() { told_door(object(), "register_door_for_npc"); }

void CScriptGameObject::unregister_door()
{
    if (CPhysicObject* const thing = thing_with_door(object(), "unregister_door_for_npc"))
        thing->unregister_door();
}

void CScriptGameObject::on_door_is_open()
{
    if (doors::door* const door = told_door(object(), "on_door_is_open"))
        ai().doors().on_door_is_open(door);
}

void CScriptGameObject::on_door_is_closed()
{
    if (doors::door* const door = told_door(object(), "on_door_is_closed"))
        ai().doors().on_door_is_closed(door);
}

bool CScriptGameObject::is_door_locked_for_npc() const
{
    doors::door const* const door = asked_door(object(), "is_door_locked_for_npc");
    return door && ai().doors().is_door_locked(door);
}

void CScriptGameObject::lock_door_for_npc()
{
    if (doors::door* const door = told_door(object(), "lock_door_for_npc"))
        ai().doors().lock_door(door);
}

void CScriptGameObject::unlock_door_for_npc()
{
    if (doors::door* const door = told_door(object(), "unlock_door_for_npc"))
        ai().doors().unlock_door(door);
}

bool CScriptGameObject::is_door_blocked_by_npc() const
{
    doors::door const* const door = asked_door(object(), "is_door_blocked_by_npc");
    return door && ai().doors().is_door_blocked(door);
}

//Alundaio: Methods for exporting the ability to detach/attach addons for magazined weapons
void CScriptGameObject::Weapon_AddonAttach(CScriptGameObject* item)
{
    auto weapon = smart_cast<CWeaponMagazined*>(&object());
    if (!weapon)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CWeaponMagazined : cannot access class member Weapon_AddonAttach!");
        return;
    }

    CInventoryItem* pItm = item->object().cast_inventory_item();
    if (!pItm)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CWeaponMagazined : trying to attach non-CInventoryItem!");
        return;
    }

    if (weapon->CanAttach(pItm))
        weapon->Attach(pItm, true);
}

void CScriptGameObject::Weapon_AddonDetach(pcstr item_section)
{
    auto weapon = smart_cast<CWeaponMagazined*>(&object());
    if (!weapon)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CWeaponMagazined : cannot access class member Weapon_AddonDetach!");
        return;
    }

    if (weapon->CanDetach(item_section))
        weapon->Detach(item_section, true);
}

bool CScriptGameObject::AddUpgrade(pcstr upgrade)
{
    CInventoryItem* item = smart_cast<CInventoryItem*>(&object());
    if (!item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CInventoryItem : cannot access class member AddUpgrade!");
        return false;
    }

    if (!pSettings->section_exist(upgrade))
        return false;

    return upgrades::add(*item, upgrade);
}

bool CScriptGameObject::InstallUpgrade(pcstr upgrade)
{
    CInventoryItem* item = smart_cast<CInventoryItem*>(&object());
    if (!item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CInventoryItem : cannot access class member InstallUpgrade!");
        return false;
    }

    if (!pSettings->section_exist(upgrade))
        return false;

    return upgrades::install(*item, upgrade);
}

bool CScriptGameObject::CanAddUpgrade(pcstr upgrade) const
{
    CInventoryItem* item = smart_cast<CInventoryItem*>(&object());
    if (!item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CInventoryItem : cannot access class member CanAddUpgrade!");
        return false;
    }

    if (!pSettings->section_exist(upgrade))
        return false;

    return upgrades::can_add(*item, upgrade);
}

bool CScriptGameObject::CanInstallUpgrade(pcstr upgrade) const
{
    CInventoryItem* item = smart_cast<CInventoryItem*>(&object());
    if (!item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CInventoryItem : cannot access class member CanInstallUpgrade!");
        return false;
    }

    if (!pSettings->section_exist(upgrade))
        return false;

    return upgrades::can_install(*item, upgrade);
}

bool CScriptGameObject::HasUpgrade(pcstr upgrade) const
{
    CInventoryItem* item = smart_cast<CInventoryItem*>(&object());
    if (!item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CInventoryItem : cannot access class member HasUpgrade!");
        return false;
    }

    if (!pSettings->section_exist(upgrade))
        return false;

    return item->has_upgrade(upgrade);
}

bool CScriptGameObject::HasUpgradeGroup(pcstr upgrade_group) const
{
    CInventoryItem* item = smart_cast<CInventoryItem*>(&object());
    if (!item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CInventoryItem : cannot access class member HasUpgradeGroup!");
        return false;
    }

    if (!pSettings->section_exist(upgrade_group))
        return false;

    return item->has_upgrade_group(upgrade_group);
}

bool CScriptGameObject::HasUpgradeGroupByUpgradeId(pcstr upgrade) const
{
    CInventoryItem* item = smart_cast<CInventoryItem*>(&object());
    if (!item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "CInventoryItem : cannot access class member HasUpgradeGroupByUpgradeId!");
        return false;
    }

    if (!pSettings->section_exist(upgrade))
        return false;

    return item->has_upgrade_group_by_upgrade_id(upgrade);
}

void CScriptGameObject::IterateInstalledUpgrades(luabind::functor<void> functor)
{
    CInventoryItem* Item = smart_cast<CInventoryItem*>(&object());
    if (!Item)
        return;

    for (auto upgrade : Item->get_upgrades())
        functor(upgrade.c_str(), object().lua_game_object());
}

CScriptGameObject* CScriptGameObject::ItemOnBelt(u32 item_id) const
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CInventoryOwner : cannot access class member item_on_belt!");
        return nullptr;
    }

    const auto& belt = inventory_owner->inventory().m_belt;
    if (item_id >= belt.size())
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "item_on_belt: item id outside belt!");
        return nullptr;
    }

    CInventoryItem* result = belt[item_id];
    return result ? result->object().lua_game_object() : nullptr;
}

bool CScriptGameObject::IsOnBelt(CScriptGameObject* obj) const
{
    CInventoryItem* inventory_item = smart_cast<CInventoryItem*>(&obj->object());
    if (!inventory_item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CInventoryItem : cannot access class member is_on_belt!");
        return false;
    }

    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CInventoryOwner : cannot access class member is_on_belt!");
        return false;
    }

    return inventory_owner->inventory().InBelt(inventory_item);
}

u32 CScriptGameObject::BeltSize() const
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CInventoryOwner : cannot access class member move_to_belt!");
        return 0;
    }

    return inventory_owner->inventory().m_belt.size();
}

float CScriptGameObject::GetActorMaxWeight() const
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member GetActorMaxWeight!");
        return false;
    }
    return pActor->inventory().GetMaxWeight();
}

void CScriptGameObject::SetActorMaxWeight(float max_weight)
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member SetActorMaxWeight!");
        return;
    }
    pActor->inventory().SetMaxWeight(max_weight);
}

void CScriptGameObject::SetRadiationDetector(bool enabled)
{
    if (CActor* actor = smart_cast<CActor*>(&object()))
        actor->hazards().SwitchClicks(enabled);
}

void CScriptGameObject::SetActorRecoilCoeff(float recoil_coeff)
{
    if (!std::isfinite(recoil_coeff) || recoil_coeff < 0.f)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "set_actor_recoil_coeff expects a finite non-negative value");
        return;
    }

    CActor* actor = smart_cast<CActor*>(&object());
    if (!actor)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CActor : cannot access class member SetActorRecoilCoeff!");
        return;
    }

    actor->m_fRecoilCoeff = recoil_coeff;
}

void CScriptGameObject::SetActorZoomInertion(float zoom_inertion)
{
    CActor* actor = smart_cast<CActor*>(&object());
    if (!actor)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CActor : cannot access class member SetActorZoomInertion!");
        return;
    }

    actor->m_fZoomInertion = zoom_inertion;
}

void CScriptGameObject::SetActorAdrenalineTime(float time)
{
    CActor* actor = smart_cast<CActor*>(&object());
    if (!actor)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CActor : cannot access class member SetActorAdrenalineTime!");
        return;
    }

    actor->adrenaline().set(time);
}

float CScriptGameObject::GetRadiationDetector() const
{
    CActor* actor = smart_cast<CActor*>(&object());
    return actor ? actor->hazards().RadiationPeriod() : 0.f;
}

float CScriptGameObject::SleepForecast(float game_seconds, float satiety_add, float psy_add, float radiation_add)
{
    CActor* actor = smart_cast<CActor*>(&object());
    if (!actor || !std::isfinite(game_seconds) || game_seconds <= 0.f)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "sleep_forecast: the actor and a positive duration");
        return 1.f;
    }
    const auto sane = [](float v) { return std::isfinite(v) ? v : 0.f; };
    return actor->conditions()
        .ForecastTimeJump(game_seconds, sane(satiety_add), sane(psy_add), sane(radiation_add))
        .least_health;
}

u32 CScriptGameObject::SleepForecastCause() const
{
    const CActor* actor = smart_cast<const CActor*>(&object());
    return actor ? u32(actor->conditions().LastForecast().cause) : 0u;
}

// получить и задать максимальный вес при котором можно ходить
float CScriptGameObject::GetActorMaxWalkWeight() const
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member GetActorMaxWalkWeight!");
        return false;
    }
    return pActor->conditions().m_MaxWalkWeight;
}

void CScriptGameObject::SetActorMaxWalkWeight(float max_walk_weight)
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member SetActorMaxWalkWeight!");
        return;
    }
    pActor->conditions().m_MaxWalkWeight = max_walk_weight;
}

////////////////////////////////////////////////////////////////////////////////////////////////////////
// получить и задать доп. вес для костюма
float CScriptGameObject::GetAdditionalMaxWeight() const
{
    CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&object());
    CBackpack* backpack = smart_cast<CBackpack*>(&object());
    // Dead Air keeps its kits (class SCRPTART, an artefact) in the backpack slot with an
    // additional_inventory_weight of their own; a script asking the slot for its bonus gets
    // the artefact's, not an error.
    if (const CArtefact* artefact = smart_cast<const CArtefact*>(&object()))
        return artefact->AdditionalInventoryWeight();
    if (!outfit && !backpack)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CCustomOutfit : cannot access class member GetAdditionalMaxWeight!");
        return false;
    }

    if (outfit)
        return outfit->m_additional_weight2;

    return backpack->m_additional_weight2;
}

float CScriptGameObject::GetAdditionalMaxWalkWeight() const
{
    CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&object());
    CBackpack* backpack = smart_cast<CBackpack*>(&object());
    // Dead Air keeps its kits (class SCRPTART, an artefact) in the backpack slot with an
    // additional_inventory_weight of their own; a script asking the slot for its bonus gets
    // the artefact's, not an error.
    if (const CArtefact* artefact = smart_cast<const CArtefact*>(&object()))
        return artefact->AdditionalInventoryWeight();
    if (!outfit && !backpack)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CCustomOutfit : cannot access class member GetAdditionalMaxWalkWeight!");
        return false;
    }

    if (outfit)
        return outfit->m_additional_weight2;

    return backpack->m_additional_weight2;
}

void CScriptGameObject::SetAdditionalMaxWeight(float add_max_weight)
{
    CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&object());
    CBackpack* backpack = smart_cast<CBackpack*>(&object());
    if (CArtefact* artefact = smart_cast<CArtefact*>(&object()))
    {
        artefact->SetAdditionalInventoryWeight(add_max_weight);
        return;
    }
    if (!outfit && !backpack)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CCustomOutfit : cannot access class member SetAdditionalMaxWeight!");
        return;
    }

    if (outfit)
        outfit->m_additional_weight2 = add_max_weight;

    if (backpack)
        backpack->m_additional_weight2 = add_max_weight;
}

void CScriptGameObject::SetAdditionalMaxWalkWeight(float add_max_walk_weight)
{
    CCustomOutfit* outfit = smart_cast<CCustomOutfit*>(&object());
    CBackpack* backpack = smart_cast<CBackpack*>(&object());
    if (CArtefact* artefact = smart_cast<CArtefact*>(&object()))
    {
        artefact->SetAdditionalInventoryWeight(add_max_walk_weight);
        return;
    }
    if (!outfit && !backpack)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CCustomOutfit : cannot access class member SetAdditionalMaxWalkWeight!");
        return;
    }

    if (outfit)
        outfit->m_additional_weight = add_max_walk_weight;

    if (backpack)
        backpack->m_additional_weight = add_max_walk_weight;
}

////////////////////////////////////////////////////////////////////////////////////////////////////////
// получить суммарный вес инвентаря
float CScriptGameObject::GetTotalWeight() const
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CInventoryOwner : cannot access class member GetTotalWeight!");
        return false;
    }
    return inventory_owner->inventory().TotalWeight();
}

// получить вес предмета
float CScriptGameObject::Weight() const
{
    CInventoryItem* inventory_item = smart_cast<CInventoryItem*>(&object());
    if (!inventory_item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CSciptEntity : cannot access class member Weight!");
        return false;
    }
    return inventory_item->Weight();
}

void CScriptGameObject::SetWeight(float w)
{
    CInventoryItem* inventory_item = smart_cast<CInventoryItem*>(&object());
    if (!inventory_item)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CSciptEntity : cannot access class member SetWeight!");
        return;
    }

    CArtefact* artefact = object().cast_artefact();
    if (artefact)
    {
        artefact->SetRuntimeWeight(w);
        return;
    }

    inventory_item->SetWeight(w);
}

float CScriptGameObject::GetActorJumpSpeed() const
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member GetActorJumpSpeed!");
        return false;
    }
    return pActor->m_gait.jump;
}

void CScriptGameObject::SetActorJumpSpeed(float jump_speed)
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member SetActorJumpSpeed!");
        return;
    }
    pActor->m_gait.jump = jump_speed;
}

float CScriptGameObject::GetActorSprintKoef() const
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member GetActorJumpSpeed!");
        return false;
    }
    return pActor->m_gait.sprint;
}

void CScriptGameObject::SetActorSprintKoef(float sprint_koef)
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member SetActorJumpSpeed!");
        return;
    }
    pActor->m_gait.sprint = sprint_koef;
}

float CScriptGameObject::GetActorRunCoef() const
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member GetActorJumpSpeed!");
        return false;
    }
    return pActor->m_gait.run;
}

void CScriptGameObject::SetActorRunCoef(float run_coef)
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member SetActorJumpSpeed!");
        return;
    }
    pActor->m_gait.run = run_coef;
}

float CScriptGameObject::GetActorRunBackCoef() const
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member GetActorJumpSpeed!");
        return false;
    }
    return pActor->m_gait.run_back;
}

void CScriptGameObject::SetActorRunBackCoef(float run_back_coef)
{
    CActor* pActor = smart_cast<CActor*>(&object());
    if (!pActor)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error,
                                        "CActor : cannot access class member SetActorJumpSpeed!");
        return;
    }
    pActor->m_gait.run_back = run_back_coef;
}

void CScriptGameObject::SetCharacterIcon(pcstr iconName)
{
    CInventoryOwner* pInventoryOwner = smart_cast<CInventoryOwner*>(&object());

    if (!pInventoryOwner)
    {
        GEnv.ScriptEngine->script_log(LuaMessageType::Error, "SetCharacterIcon available only for InventoryOwner");
        return;
    }
    pInventoryOwner->SetIcon(iconName);
}
//-Alundaio

void CScriptGameObject::IterateBelt(luabind::functor<bool> functor, luabind::object object)
{
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(&this->object());
    if (!inventory_owner)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::IterateBelt non-CInventoryOwner object !!!");
        return;
    }

    for (PIItem item : inventory_owner->inventory().m_belt)
        if (functor(object, item->object().lua_game_object()) == true)
            return;
}

u32 CScriptGameObject::GetActorMovementState()
{
    CActor* actor = smart_cast<CActor*>(&object());
    if (!actor)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::get_actor_movement_state non-CActor object !!!");
        return 0;
    }
    return actor->MovingState();
}

// Scenes park the weapon in the ruck and bring it back through the inventory's own events.
// The slot packet carries only the slot number: that is what Actor_Events reads.
void CScriptGameObject::MoveItemToRuck(CScriptGameObject* pItem)
{
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(&object());
    if (!owner || !pItem)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::move_to_ruck non-CInventoryOwner object !!!");
        return;
    }

    CInventoryItem* item = smart_cast<CInventoryItem*>(&pItem->object());
    if (!item || !owner->inventory().CanPutInRuck(item))
        return;

    Level().Post({ GEG_PLAYER_ITEM2RUCK, owner->object_id(), GameEvent::Object{ item->object().ID() } });
}

void CScriptGameObject::MoveItemToSlot(CScriptGameObject* pItem, u16 slot_id)
{
    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(&object());
    if (!owner || !pItem)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CScriptGameObject::move_to_slot non-CInventoryOwner object !!!");
        return;
    }

    CInventoryItem* item = smart_cast<CInventoryItem*>(&pItem->object());
    if (!item)
        return;

    // An occupied slot is vacated first, or the item silently does not land.
    if (CInventoryItem* in_slot = owner->inventory().ItemFromSlot(slot_id))
    {
        Level().Post({ GEG_PLAYER_ITEM2RUCK, owner->object_id(), GameEvent::Object{ in_slot->object().ID() } });
    }

    Level().Post({ GEG_PLAYER_ITEM2SLOT, owner->object_id(), GameEvent::ItemToSlot{ item->object().ID(), slot_id } });
}

void CScriptGameObject::UnblockAllSlots()
{
    if (smart_cast<CActor*>(&object()))
        player_hands()->yield_all(hands::Owner::Script);
}
