#include "pch_script.h"
#include "InventoryOwner.h"
#include "entity_alive.h"
#include "PDA.h"
#include "Actor.h"
#include "Inventory.h"
#include "xrServer_Objects_ALife_Items.h"
#include "character_info.h"
#include "script_game_object.h"
#include "xrScriptEngine/script_engine.hpp"
#include "AI_PhraseDialogManager.h"
#include "Level.h"
#include "game_base_space.h"
#include "xrServer.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife_registry_wrappers.h"
#include "relation_registry.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "game_object_space.h"
#include "ai/monsters/basemonster/base_monster.h"
#include "alife_object_registry.h"
#include "CustomOutfit.h"
#include "Bolt.h"

CInventoryOwner::CInventoryOwner()
    : m_inventory(xr_new<CInventory>(*this)),
      bDisableBreakDialog(false),
      m_tmp_active_slot_num(NO_ACTIVE_SLOT),
      m_play_show_hide_reload_sounds(true),
      m_known_info_registry(xr_new<CInfoPortionWrapper>()),
      m_pCharacterInfo(xr_new<CCharacterInfo>()),
      m_need_osoznanie_mode(false),
      m_deadbody_can_take(true),
      m_deadbody_closed(false)
{
    EnableTalk();
    EnableTrade();
}

IFactoryObject* CInventoryOwner::_construct()
{
    return (smart_cast<IFactoryObject*>(this));
}

CInventoryOwner::~CInventoryOwner()
{
    xr_delete(m_inventory);
    xr_delete(m_pCharacterInfo);
    xr_delete(m_known_info_registry);
}

void CInventoryOwner::Load(LPCSTR section)
{
    if (pSettings->line_exist(section, "inv_max_weight"))
        m_inventory->SetMaxWeight(pSettings->r_float(section, "inv_max_weight"));

    m_need_osoznanie_mode = pSettings->read_if_exists(section, "need_osoznanie_mode", false);
}

void CInventoryOwner::reload(LPCSTR section)
{
    inventory().Clear();
    inventory().SetSlotsUseful(true);

    m_money = 0;
    m_bTrading = false;
    m_bTalking = false;
    m_pTalkPartner = nullptr;

    CAttachmentOwner::reload(section);
}

void CInventoryOwner::reinit()
{
    CAttachmentOwner::reinit();
    m_item_to_spawn = shared_str();
    m_ammo_in_box_to_spawn = 0;
}

// call this after CGameObject::net_Spawn
bool CInventoryOwner::net_Spawn(CSE_Abstract* DC)
{
    //получить указатель на объект, InventoryOwner
    // m_inventory->setSlotsBlocked(false);
    CGameObject* pThis = smart_cast<CGameObject*>(this);
    if (!pThis)
        return FALSE;
    m_trade_terms = TradeTerms(pSettings->read_if_exists<pcstr>(pThis->cNameSect(), "trade_section", "trade"));
    CSE_Abstract* E = (CSE_Abstract*)(DC);

    CSE_ALifeTraderAbstract* pTrader = nullptr;
    if (E)
        pTrader = smart_cast<CSE_ALifeTraderAbstract*>(E);
    if (!pTrader)
        return FALSE;

    R_ASSERT(pTrader->character_profile().size());

    //синхронизируем параметры персонажа с серверным объектом
    CharacterInfo().Init(pTrader);

    //-------------------------------------
    m_known_info_registry->registry().init(E->ID);
    //-------------------------------------

    CAI_PhraseDialogManager* dialog_manager = smart_cast<CAI_PhraseDialogManager*>(this);
    if (dialog_manager && !dialog_manager->GetStartDialog().size())
    {
        dialog_manager->SetStartDialog(CharacterInfo().StartDialog());
        dialog_manager->SetDefaultStartDialog(CharacterInfo().StartDialog());
    }
    m_game_name = pTrader->m_character_name;

    m_deadbody_can_take = pTrader->m_deadbody_can_take;
    m_deadbody_closed = pTrader->m_deadbody_closed;

    return TRUE;
}

void CInventoryOwner::net_Destroy()
{
    CAttachmentOwner::net_Destroy();

    inventory().Clear();
    inventory().SetActiveSlot(NO_ACTIVE_SLOT);
}

void CInventoryOwner::save(NET_Packet& output_packet)
{
    if (inventory().GetActiveSlot() == NO_ACTIVE_SLOT)
        output_packet.w_u8((u8)NO_ACTIVE_SLOT);
    else
        output_packet.w_u8((u8)inventory().GetActiveSlot());

    CharacterInfo().save(output_packet);
    save_data(m_game_name, output_packet);
    save_data(m_money, output_packet);
}
void CInventoryOwner::load(IReader& input_packet)
{
    u8 active_slot = input_packet.r_u8();
    if (active_slot == NO_ACTIVE_SLOT)
        inventory().SetActiveSlot(NO_ACTIVE_SLOT);

    m_tmp_active_slot_num = active_slot;

    CharacterInfo().load(input_packet);
    load_data(m_game_name, input_packet);
    load_data(m_money, input_packet);
}

void CInventoryOwner::UpdateInventoryOwner(u32 deltaT)
{
    inventory().Update();

    if (IsTrading())
    {
        //если мы умерли, то нет "trade"
        if (!is_alive())
        {
            StopTrading();
        }
    }

    if (IsTalking())
    {
        //если наш собеседник перестал говорить с нами,
        //то и нам нечего ждать.
        if (!m_pTalkPartner || !m_pTalkPartner->IsTalking())
        {
            StopTalk();
        }

        //если мы умерли, то тоже не говорить
        if (!is_alive())
        {
            StopTalk();
        }
    }
}

//достать PDA из специального слота инвентаря
CPda* CInventoryOwner::GetPDA() const { return (CPda*)(m_inventory->ItemFromSlot(PDA_SLOT)); }

//состояние диалога

//нам предлагают поговорить,
//проверяем наше отношение
//и если не враг начинаем разговор
bool CInventoryOwner::OfferTalk(CInventoryOwner* talk_partner)
{
    if (!IsTalkEnabled())
        return false;

    //проверить отношение к собеседнику
    CEntityAlive* pPartnerEntityAlive = smart_cast<CEntityAlive*>(talk_partner);
    R_ASSERT(pPartnerEntityAlive);

    if (!is_alive() || !pPartnerEntityAlive->g_Alive())
        return false;

    StartTalk(talk_partner);

    return true;
}

void CInventoryOwner::StartTalk(CInventoryOwner* talk_partner, bool start_trade)
{
    m_bTalking = true;
    m_pTalkPartner = {talk_partner, talk_partner ? talk_partner->cast_game_object() : nullptr};
}
#include "GameUI.h"
#include "ui/UITalkWnd.h"

void CInventoryOwner::StopTalk()
{
    m_pTalkPartner = nullptr;
    m_bTalking = false;

    CGameUI* gameUi = CurrentGameUI();
    if (gameUi && gameUi->TalkMenu->IsShown())
        gameUi->TalkMenu->Stop();
}

bool CInventoryOwner::IsTalking() { return m_bTalking; }
void CInventoryOwner::StartTrading() { m_bTrading = true; }
void CInventoryOwner::StopTrading()
{
    m_bTrading = false;

    CGameUI* gameUi = CurrentGameUI();
    if (gameUi)
    {
        gameUi->HideActorMenu();
    }
}

bool CInventoryOwner::IsTrading() { return m_bTrading; }
//==============
void CInventoryOwner::renderable_Parts(SceneParts& parts)
{
    if (inventory().ActiveItem())
        inventory().ActiveItem()->object().renderable_Parts(parts);

    CAttachmentOwner::renderable_Parts(parts);
}

void CInventoryOwner::OnItemTake(CInventoryItem* inventory_item)
{
    CGameObject* object = smart_cast<CGameObject*>(this);
    VERIFY(object);
    if (const auto& listener = object->callback(GameObject::eOnItemTake))
        listener(inventory_item->object().lua_game_object());

    attach(inventory_item);

    if (m_tmp_active_slot_num != NO_ACTIVE_SLOT && inventory_item->CurrPlace() == eItemPlaceSlot &&
        inventory_item->CurrSlot() == m_tmp_active_slot_num)
    {
        if (inventory().ItemFromSlot(m_tmp_active_slot_num))
        {
            inventory().Activate(m_tmp_active_slot_num);
            m_tmp_active_slot_num = NO_ACTIVE_SLOT;
        }
    }
}

//возвращает текуший разброс стрельбы с учетом движения (в радианах)
float CInventoryOwner::GetWeaponAccuracy() const { return 0.f; }
//максимальный переносимы вес
float CInventoryOwner::MaxCarryWeight() const
{
    float ret = inventory().GetMaxWeight();

    const CCustomOutfit* outfit = GetOutfit();
    if (outfit)
        ret += outfit->m_additional_weight2 * outfit->GetCondition();

    const CBackpack* backpack = GetBackpack();
    if (backpack)
        ret += backpack->m_additional_weight2 * backpack->GetCondition();

    return ret;
}

void CInventoryOwner::spawn_supplies()
{
    CGameObject* game_object = smart_cast<CGameObject*>(this);
    VERIFY(game_object);
    if (smart_cast<CBaseMonster*>(this))
        return;

    if (use_bolts())
        Level().spawn_item(
            "bolt", game_object->Position(), game_object->ai_location().level_vertex_id(), game_object->ID());

    if (!ai().get_alife())
    {
        CSE_Abstract* abstract = Level().spawn_item("device_pda", game_object->Position(),
            game_object->ai_location().level_vertex_id(), game_object->ID(), true);
        CSE_ALifeItemPDA* pda = smart_cast<CSE_ALifeItemPDA*>(abstract);
        R_ASSERT(pda);
        pda->m_original_owner = (u16)game_object->ID();
        NET_Packet P;
        abstract->Spawn_Write(P, TRUE);
        Level().Send(P);
        F_entity_Destroy(abstract);
    }
}

//игровое имя
LPCSTR CInventoryOwner::Name() const
{
    return m_game_name.c_str();
}

LPCSTR CInventoryOwner::IconName() const { return CharacterInfo().IconName().c_str(); }
void CInventoryOwner::NewPdaContact(CInventoryOwner* pInvOwner) {}
void CInventoryOwner::LostPdaContact(CInventoryOwner* pInvOwner) {}
//////////////////////////////////////////////////////////////////////////
//для работы с relation system
u16 CInventoryOwner::object_id() const { return smart_cast<const CGameObject*>(this)->ID(); }
//////////////////////////////////////////////////////////////////////////
//установка группировки на клиентском и серверном объкте

void CInventoryOwner::SetName(LPCSTR new_name)
{
    CEntityAlive* entityAlive = smart_cast<CEntityAlive*>(this);
    VERIFY(entityAlive);

    CSE_Abstract* serverEntity = ai().alife().objects().object(entityAlive->ID(), false);
    if (!serverEntity)
        return;

    m_game_name = new_name;
    if (CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(serverEntity))
        trader->m_character_name = new_name;
}

void CInventoryOwner::SetIcon(const shared_str& icon)
{
    const shared_str& shown = icon.size() ? icon : Character().icon;
    CharacterInfo().SetIcon(shown);
    if (CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(ai().alife().objects().object(object_id(), false)))
        trader->m_icon_name = shown;
}

void CInventoryOwner::SetCommunity(CHARACTER_COMMUNITY_INDEX new_community)
{
    CEntityAlive* EA = smart_cast<CEntityAlive*>(this);
    VERIFY(EA);

    CSE_Abstract* e_entity = ai().alife().objects().object(EA->ID(), false);
    if (!e_entity)
        return;

    CharacterInfo().SetCommunity(new_community);
    if (EA->g_Alive())
    {
        EA->ChangeTeam(CharacterInfo().Community().team(), EA->g_Squad(), EA->g_Group());
    }

    // XXX: special case for trader, investigate if we can get rid of it
    CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(e_entity);
    if (!trader)
        return;
    trader->m_community_index = new_community;
}

void CInventoryOwner::SetMonsterCommunity() const
{
    CHARACTER_COMMUNITY community;
    community.set("monster", true);
    if (community.index() != NO_COMMUNITY_INDEX)
        CharacterInfo().SetCommunity(community.index());
}

void CInventoryOwner::SetRank(CHARACTER_RANK_VALUE rank)
{
    CEntityAlive* EA = smart_cast<CEntityAlive*>(this);
    VERIFY(EA);
    CSE_Abstract* e_entity = ai().alife().objects().object(EA->ID(), false);
    if (!e_entity)
        return;
    CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(e_entity);
    if (!trader)
        return;

    CharacterInfo().SetRank(rank);
    trader->m_rank = rank;
}

void CInventoryOwner::ChangeRank(CHARACTER_RANK_VALUE delta) { SetRank(Rank() + delta); }
void CInventoryOwner::SetReputation(CHARACTER_REPUTATION_VALUE reputation)
{
    CEntityAlive* EA = smart_cast<CEntityAlive*>(this);
    VERIFY(EA);
    CSE_Abstract* e_entity = ai().alife().objects().object(EA->ID(), false);
    if (!e_entity)
        return;

    CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(e_entity);
    if (!trader)
        return;

    CharacterInfo().SetReputation(reputation);
    trader->m_reputation = reputation;
}

void CInventoryOwner::ChangeReputation(CHARACTER_REPUTATION_VALUE delta) { SetReputation(Reputation() + delta); }
void CInventoryOwner::OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy)
{
    CGameObject* object = smart_cast<CGameObject*>(this);
    VERIFY(object);
    if (const auto& listener = object->callback(GameObject::eOnItemDrop))
        listener(inventory_item->object().lua_game_object());

    detach(inventory_item);
}

void CInventoryOwner::OnItemDropUpdate() {}

void CInventoryOwner::OnItemBelt(CInventoryItem* inventory_item, const SInvItemPlace& previous_place)
{
    /* avo: script callback */
    CGameObject* object = smart_cast<CGameObject*>(this);
    VERIFY(object);
    if (const auto& listener = object->callback(GameObject::eItemToBelt))
        listener(inventory_item->object().lua_game_object());
}

void CInventoryOwner::OnItemRuck(CInventoryItem* inventory_item, const SInvItemPlace& previous_place)
{
    /* avo: script callback */
    CGameObject* object = smart_cast<CGameObject*>(this);
    VERIFY(object);
    if (const auto& listener = object->callback(GameObject::eItemToRuck))
        listener(inventory_item->object().lua_game_object());

    detach(inventory_item);
}

void CInventoryOwner::OnItemSlot(CInventoryItem* inventory_item, const SInvItemPlace& previous_place)
{
    /* avo: script callback */
    CGameObject* object = smart_cast<CGameObject*>(this);
    VERIFY(object);
    if (const auto& listener = object->callback(GameObject::eItemToSlot))
        listener(inventory_item->object().lua_game_object());

    attach(inventory_item);
}

CCustomOutfit* CInventoryOwner::GetOutfit() const
{
    return smart_cast<CCustomOutfit*>(inventory().ItemFromSlot(OUTFIT_SLOT));
}

CBackpack* CInventoryOwner::GetBackpack() const
{
    return smart_cast<CBackpack*>(inventory().ItemFromSlot(BACKPACK_SLOT));
}

void CInventoryOwner::on_weapon_shot_start(CWeapon* weapon) {}
void CInventoryOwner::on_weapon_shot_update() {}
void CInventoryOwner::on_weapon_shot_stop() {}
void CInventoryOwner::on_weapon_shot_remove(CWeapon* weapon) {}
void CInventoryOwner::on_weapon_hide(CWeapon* weapon) {}

void CInventoryOwner::buy_supplies(const CInifile& ini, const shared_str& section)
{
    sell_useless_items();

    const CGameObject& object = *cast_game_object();
    for (const CInifile::Item& line : ini.r_section(section).Data)
    {
        if (line.second.empty() || !pSettings->section_exist(line.first))
            continue;

        string256 number;
        const int count = atoi(_GetItem(line.second.c_str(), 0, number));
        const bool is_likely_said = _GetItemCount(line.second.c_str()) >= 2;
        const float probability = is_likely_said ? float(atof(_GetItem(line.second.c_str(), 1, number))) : 1.0f;
        for (int i = 0; i < count; ++i)
        {
            if (Random.randF() <= probability)
                Level().spawn_item(line.first.c_str(), object.Position(), object.ai_location().level_vertex_id(), object.ID(), false);
        }
    }
}

void CInventoryOwner::sell_useless_items()
{
    CGameObject* object = smart_cast<CGameObject*>(this);

    for (const PIItem item : inventory().m_all)
    {
        if (smart_cast<CBolt*>(item))
        {
            continue;
        }
        if (item->CurrSlot() && item->cast_weapon())
            continue;

        CPda* pda = smart_cast<CPda*>(item);
        if (pda)
        {
            if (pda->GetOriginalOwnerID() == object->ID())
            {
                continue;
            }
        }
        item->SetDropManual(FALSE);
        item->object().DestroyObject();
    }
}

bool CInventoryOwner::AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const
{
    return trade_terms().find(false, item->object().cNameSect());
}

void CInventoryOwner::set_money(u32 amount, bool bSendEvent)
{
    if (Character().endless_money)
        m_money = _max(m_money, amount);
    else
        m_money = amount;

    if (bSendEvent)
    {
        CGameObject* object = smart_cast<CGameObject*>(this);
        Level().Post({ GE_MONEY, object->ID(), GameEvent::Money{ m_money } });
    }
}

bool CInventoryOwner::use_default_throw_force() { return true; }
float CInventoryOwner::missile_throw_force()
{
    NODEFAULT;
#ifdef DEBUG
    return (0.f);
#endif
}

bool CInventoryOwner::use_throw_randomness() { return true; }
bool CInventoryOwner::is_alive()
{
    CEntityAlive* pEntityAlive = smart_cast<CEntityAlive*>(this);
    R_ASSERT(pEntityAlive);
    return (!!pEntityAlive->g_Alive());
}

void CInventoryOwner::deadbody_can_take(bool status)
{
    if (is_alive())
    {
        return;
    }
    m_deadbody_can_take = status;

    Level().Post(
        { GE_INV_OWNER_STATUS, object_id(), GameEvent::CorpseStatus{ m_deadbody_can_take, m_deadbody_closed } });
}

void CInventoryOwner::deadbody_closed(bool status)
{
    if (is_alive())
    {
        return;
    }
    m_deadbody_closed = status;

    Level().Post(
        { GE_INV_OWNER_STATUS, object_id(), GameEvent::CorpseStatus{ m_deadbody_can_take, m_deadbody_closed } });
}
