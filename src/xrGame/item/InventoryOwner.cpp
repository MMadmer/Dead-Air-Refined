#include "pch_script.h"
#include "item/InventoryOwner.h"
#include "object/entity_alive.h"
#include "item/PDA.h"
#include "item/Inventory.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "object/script_game_object.h"
#include "xrScriptEngine/script_engine.hpp"
#include "object/Level.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "alife/alife_registry_wrappers.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrScriptEngine/script_function.hpp"
#include "xrEngine/game_object_space.h"
#include "alife/alife_object_registry.h"
#include "item/CustomOutfit.h"
#include "item/Bolt.h"
#include "item/ActorBackpack.h"
#include "base/ai_space.h"
#include "alife/alife_registry_wrapper.h"
#include "alife/alife_simulator.h"
#include "alife/life_view.h"
#include "object/Entity.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "object/Screen.h"
#include "item/Weapon.h"
#include "base/character_definitions.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "base/xrServer_Space.h"
#include "xrUICore/Windows/UIWindow.h"

#include <algorithm>
#include <array>
#include <functional>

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

    begin_talk_with(CharacterInfo().StartDialog());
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
    // The name is the server's, it was taken in net_Spawn: a script may have given him another there.
    xr_string name_then;
    load_data(name_then, input_packet);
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

void CInventoryOwner::StopTalk()
{
    m_pTalkPartner = nullptr;
    m_bTalking = false;
}

bool CInventoryOwner::IsTalking() { return m_bTalking; }
void CInventoryOwner::StartTrading() { m_bTrading = true; }
void CInventoryOwner::StopTrading()
{
    m_bTrading = false;

    screen::end_trade();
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
    if (game_object->cast_base_monster())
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

namespace
{
constexpr u32 delivery_takes = 3000; // milliseconds until the things of one are all there

CSE_ALifeDynamicObject* trade_thing(u16 id)
{
    const CALifeSimulator* const alife = ai().get_alife();
    return alife ? alife->objects().object(id, true) : nullptr;
}

// How many of a line of `section = how many, how likely each` come at an index of supply. At the usual one the chance
// is asked as often as the line says.
u32 drawn_supply(const CInifile::Item& line, s32 index)
{
    string256 number;
    const int count = atoi(_GetItem(line.second.c_str(), 0, number));
    const bool is_likely_said = _GetItemCount(line.second.c_str()) >= 2;
    const float probability = is_likely_said ? float(atof(_GetItem(line.second.c_str(), 1, number))) : 1.0f;
    const s64 scaled = s64(count) * index;

    u32 drawn = 0;
    for (s64 i = 0; i < scaled / TradeGoods::usual; ++i)
        drawn += Random.randF() <= probability ? 1 : 0;
    if (const s64 rest = scaled % TradeGoods::usual; rest > 0)
        drawn += Random.randF() <= probability * float(rest) / float(TradeGoods::usual) ? 1 : 0;
    return drawn;
}

// What he does not trade in: bolts, the weapons in his slots, his own PDA.
bool is_traders_own(CInventoryItem& item, const CGameObject& trader)
{
    if (smart_cast<CBolt*>(&item) || (item.CurrSlot() && item.cast_weapon()))
        return true;
    CPda* const pda = smart_cast<CPda*>(&item);
    return pda && pda->GetOriginalOwnerID() == trader.ID();
}

void take_off_shelf(CInventoryItem& item)
{
    item.SetDropManual(FALSE);
    item.object().DestroyObject();
}

void put_on_shelf(const shared_str& section, const CGameObject& trader, u32 count)
{
    for (u32 i = 0; i < count; ++i)
        Level().spawn_item(
            section.c_str(), trader.Position(), trader.ai_location().level_vertex_id(), trader.ID(), false);
}

struct ShelfRow // the things of one section that were delivered
{
    xr_vector<CInventoryItem*> things;
    u32 kept = 0; // nobody touches them, but they are there
};
} // namespace

void CInventoryOwner::buy_supplies(const CInifile& ini, const shared_str& section)
{
    const CGameObject& trader = *cast_game_object();
    const TradeGoods* const goods = trade_goods();
    const auto kind_of = [&](const shared_str& of) { return goods ? goods->kind_of(of) : TradeGoods::no_kind; };
    const bool resets = ini.line_exist("trader", "life_reset") && ini.r_bool("trader", "life_reset");

    xr_flat_hash_map<shared_str, ShelfRow> delivered;
    std::array<xr_vector<CInventoryItem*>, TradeGoods::kinds> sold;
    for (const PIItem item : inventory().m_all)
    {
        if (is_traders_own(*item, trader))
            continue;
        const shared_str& of = item->object().cNameSect();
        const CSE_ALifeDynamicObject* const thing = trade_thing(item->object().ID());
        if (thing && is_kept(*thing))
            ++delivered[of].kept;
        else if (!is_sold(item->object().ID()))
            delivered[of].things.push_back(item);
        else if (const u8 kind = kind_of(of); kind < sold.size() && !resets)
            sold[kind].push_back(item);
        else
            take_off_shelf(*item);
    }

    const auto worth = [](const CInventoryItem* item) { return float(item->Cost()) * item->GetCondition(); };
    for (u8 kind = 0; kind < sold.size(); ++kind)
    {
        std::ranges::stable_sort(sold[kind], std::ranges::greater{}, worth);
        for (size_t i = goods ? goods->kept_sold(kind) : 0; i < sold[kind].size(); ++i)
            take_off_shelf(*sold[kind][i]);
    }

    const TradeGoods::Supply index = supply();
    for (const CInifile::Item& line : ini.r_section(section).Data)
    {
        if (line.second.empty() || !pSettings->section_exist(line.first))
            continue;

        const u8 kind = kind_of(line.first);
        const u32 drawn = drawn_supply(line, kind < index.size() ? index[kind] : TradeGoods::usual);
        ShelfRow& row = delivered[line.first];
        const u32 wanted = drawn - std::min(drawn, row.kept), there = u32(row.things.size());
        std::ranges::stable_sort(
            row.things, std::ranges::greater{}, [](const CInventoryItem* item) { return item->GetCondition(); });
        for (u32 i = wanted; i < there; ++i)
            take_off_shelf(*row.things[i]);
        put_on_shelf(line.first, trader, wanted - std::min(wanted, there));
        delivered.erase(line.first);
    }
    for (const auto& [of, row] : delivered)
    {
        for (CInventoryItem* const item : row.things)
            take_off_shelf(*item);
    }
    m_supplied_at = Device.dwTimeGlobal;
}

bool CInventoryOwner::refill(const CInifile& ini, const shared_str& section, u8 kind)
{
    const TradeGoods* const goods = trade_goods();
    if (!goods || kind >= TradeGoods::kinds || !ini.section_exist(section))
        return true;
    if (IsTrading() || !is_alive() || Device.dwTimeGlobal < m_supplied_at + delivery_takes)
        return false;

    const CGameObject& trader = *cast_game_object();
    xr_flat_hash_map<shared_str, u32> there;
    for (const PIItem item : inventory().m_all)
    {
        if (!is_traders_own(*item, trader) && !is_sold(item->object().ID()))
            ++there[item->object().cNameSect()];
    }

    const s32 index = supply()[kind];
    for (const CInifile::Item& line : ini.r_section(section).Data)
    {
        if (line.second.empty() || !pSettings->section_exist(line.first) || goods->kind_of(line.first) != kind)
            continue;
        const u32 wanted = drawn_supply(line, index);
        const auto known = there.find(line.first);
        put_on_shelf(line.first, trader, wanted - std::min(wanted, known != there.end() ? known->second : 0));
    }
    m_supplied_at = Device.dwTimeGlobal;
    return true;
}

u16 CInventoryOwner::trade_base() const
{
    static_assert(life::Limits::goods == TradeGoods::kinds && life::whole == TradeGoods::usual);
    const LifeView::World& world = LifeView::Now();
    if (!world || !world.map)
        return life::none;
    const auto& stores = world.state->stores;
    const auto base_at = [&](const life::Index place) {
        return place != life::none && std::ranges::contains(stores, place, &life::Store::place) ? place : life::none;
    };

    const u16 id = object_id();
    const auto* const here = smart_cast<CSE_ALifeMonsterAbstract*>(trade_thing(id));
    if (const life::Index place = here ? base_at(LifeView::Place(here->m_smart_terrain_id)) : life::none;
        place != life::none)
        return place;
    // On his way a person has a bag and no shelf.
    if (const life::Person* const person = LifeView::Person(id))
        return person->company == life::none ? life::none : base_at(world.state->companies[person->company].place);

    // Whoever serves and is no person of the life stands where the base is.
    const life::Index level = world.map->level_named(Level().name().c_str());
    const Fvector& position = smart_cast<const CGameObject*>(this)->Position();
    constexpr float reach = 150.f;
    float nearest = reach * reach;
    life::Index base = life::none;
    for (const life::Store& store : stores)
    {
        const life::Place& place = world.map->places[store.place];
        if (place.level != level || level == life::none)
            continue;
        const float distance = position.distance_to_sqr(Fvector{place.x, place.y, place.z});
        if (distance < nearest)
        {
            nearest = distance;
            base = store.place;
        }
    }
    return base;
}

TradeGoods::Supply CInventoryOwner::supply() const
{
    TradeGoods::Supply index = TradeGoods::usual_supply;
    if (const u16 base = trade_base(); base != life::none)
    {
        const auto& stores = LifeView::Now().state->stores;
        std::ranges::copy(std::ranges::find(stores, base, &life::Store::place)->index, index.begin());
    }
    return index;
}

void CInventoryOwner::mark_sold(u16 item, bool sold)
{
    if (CSE_ALifeDynamicObject* const thing = trade_thing(item))
        thing->m_flags.set(CSE_ALifeObject::flNotSold, !sold);
}

bool CInventoryOwner::is_sold(u16 item)
{
    const CSE_ALifeDynamicObject* const thing = trade_thing(item);
    return thing && !thing->m_flags.test(CSE_ALifeObject::flNotSold);
}

bool CInventoryOwner::is_kept(const CSE_ALifeDynamicObject& thing)
{
    if (thing.m_story_id != INVALID_STORY_ID || READ_IF_EXISTS(pSettings, r_bool, thing.s_name, "life_fixed", false))
        return true;
    static CScriptFunction<bool> kept("xms_nq.kept_from_npcs");
    return kept.find() && kept(thing.ID);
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
float CInventoryOwner::missile_throw_force() { return 0.f; }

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
