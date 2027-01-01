/////////////////////////////////////////////////////
// Для персонажей, имеющих инвентарь
// InventoryOwner.h
//////////////////////////////////////////////////////

#pragma once
#include "item/attachment_owner.h"
#include "xrEngine/ObjectRef.h"
#include "xrScriptEngine/script_space_forward.hpp"
#include "object/character_info.h"
#include "base/inventory_space.h"
#include "item/inventory_holder.h"
#include "item/ActorBackpack.h"
#include "base/trade_terms.h"
#include "base/factions.h"
#include "base/character_info_defs.h"

struct CharacterDefinition;
struct GameEvent;

class CSE_Abstract;
class CSE_ALifeDynamicObject;
class CSE_ALifeTraderAbstract;
class CInventory;
class CInventoryItem;
class CPda;
class CGameObject;
class CEntityAlive;
class CCustomZone;
class CInfoPortionWrapper;
class KnownInfos;
class NET_Packet;
class CWeapon;
class CCustomOutfit;

class CInventoryOwner : public CAttachmentOwner, public IInventoryHolder
{
public:
    CInventoryOwner();
    virtual ~CInventoryOwner();

public:
    virtual CInventoryOwner* cast_inventory_owner() { return this; }

    CGameObject& holder_object() override { return *cast_game_object(); }
    CInventoryOwner* holder_character() override { return this; }
public:
    virtual IFactoryObject* _construct();
    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void net_Destroy() override;
    void Init();
    virtual void Load(LPCSTR section);
    virtual void reinit() override;
    virtual void reload(LPCSTR section) override;
    virtual void OnEvent(const GameEvent& event);

    // serialization
    virtual void save(NET_Packet& output_packet);
    virtual void load(IReader& input_packet);

    //обновление
    virtual void UpdateInventoryOwner(u32 deltaT);
    bool CanPutInSlot(PIItem item, u32 slot) override { return true; }
    CPda* GetPDA() const;

    // инвентарь
    CInventory* m_inventory;

    ////////////////////////////////////
    //торговля и общение с персонажем

    virtual bool AllowItemToTrade(CInventoryItem const* item, const SInvItemPlace& place) const;
    virtual void OnFollowerCmd(int cmd){}; // redefine for CAI_Stalkker
    bool bDisableBreakDialog;

    //для включения разговора
    virtual bool OfferTalk(CInventoryOwner* talk_partner);
    virtual void StartTalk(CInventoryOwner* talk_partner, bool start_trade = true);
    virtual void StopTalk();
    virtual bool IsTalking();
    // The dialog of its profile, for who has none of his own yet.
    virtual void begin_talk_with(const shared_str& /*dialog*/) {}
    // Its own voice says the phrase; false when it has none, and the talk plays the sound itself.
    virtual bool say(pcstr /*sound*/) { return false; }
    virtual bool stop_saying() { return false; }

    void StartTrading();
    void StopTrading();
    bool IsTrading();

    virtual void EnableTalk() { m_bAllowTalk = true; }
    virtual void DisableTalk() { m_bAllowTalk = false; }
    virtual bool IsTalkEnabled() { return m_bAllowTalk; }
    void EnableTrade() { m_bAllowTrade = true; }
    void DisableTrade() { m_bAllowTrade = false; }
    bool IsTradeEnabled() { return m_bAllowTrade; }
    void EnableInvUpgrade() { m_bAllowInvUpgrade = true; }
    void DisableInvUpgrade() { m_bAllowInvUpgrade = false; }
    bool IsInvUpgradeEnabled() { return m_bAllowInvUpgrade; }
    CInventoryOwner* GetTalkPartner() { return m_pTalkPartner; }
    virtual void NewPdaContact(CInventoryOwner*);
    virtual void LostPdaContact(CInventoryOwner*);

    //игровое имя
    virtual LPCSTR Name() const;
    LPCSTR IconName() const;
    u32 get_money() const { return m_money; }
    void set_money(u32 amount, bool bSendEvent);
    bool is_alive();

protected:
    u32 m_money;
    // торговля
    bool m_bTrading;
    bool m_bTalking;
    ObjectRef<CInventoryOwner> m_pTalkPartner;

    bool m_bAllowTalk;
    bool m_bAllowTrade;
    bool m_bAllowInvUpgrade;

    u16 m_tmp_active_slot_num;

    bool m_play_show_hide_reload_sounds;
    //////////////////////////////////////////////////////////////////////////
    // сюжетная информация
public:
    //персонаж получил новую порцию информации
    virtual bool OnReceiveInfo(shared_str info_id) const;
    //убрать информацию
    virtual void OnDisableInfo(shared_str info_id) const;
    //передать/удалить информацию через сервер
    virtual void TransferInfo(shared_str info_id, bool add_info) const;
    //есть ли информация у персонажа
    bool HasInfo(const shared_str& info_id) const;
    bool HasInfo(pcstr info_id) const;

    // Null until the first one comes.
    const KnownInfos* GetKnownInfos() const;

    CInfoPortionWrapper* m_known_info_registry;

    //////////////////////////////////////////////////////////////////////////
    // инвентарь
public:
    const CInventory& inventory() const
    {
        VERIFY(m_inventory);
        return (*m_inventory);
    }
    CInventory& inventory()
    {
        VERIFY(m_inventory);
        return (*m_inventory);
    }

    //возвращает текуший разброс стрельбы (в радианах) с учетом движения
    virtual float GetWeaponAccuracy() const;
    //максимальный переносимы вес
    float MaxCarryWeight() const override;

    CCustomOutfit* GetOutfit() const;
    CBackpack* GetBackpack() const;

    bool CanPlayShHdRldSounds() const { return m_play_show_hide_reload_sounds; };
    void SetPlayShHdRldSounds(bool play) { m_play_show_hide_reload_sounds = play; };
    //////////////////////////////////////////////////////////////////////////
    //игровые характеристики персонажа
public:
    CCharacterInfo& CharacterInfo() const
    {
        VERIFY(m_pCharacterInfo);
        return *m_pCharacterInfo;
    }
    const CharacterDefinition& Character() const { return CharacterInfo().Character(); }
    //установка группировки на клиентском и серверном объкте
    void SetName(LPCSTR new_name);
    virtual void SetCommunity(CHARACTER_COMMUNITY_INDEX);
    virtual void SetRank(CHARACTER_RANK_VALUE);
    virtual void ChangeRank(CHARACTER_RANK_VALUE);
    virtual void SetReputation(CHARACTER_REPUTATION_VALUE);
    virtual void ChangeReputation(CHARACTER_REPUTATION_VALUE);

    // None for the one of his character.
    void SetIcon(const shared_str& icon);

    void SetMonsterCommunity() const;
    // By the record of this person, whose rank, reputation and community his character shows.
    void LearnOf(const CSE_ALifeTraderAbstract& person, bool joined);

    //для работы с relation system
    u16 object_id() const;
    CHARACTER_COMMUNITY_INDEX Community() const { return CharacterInfo().Community().index(); };
    CHARACTER_RANK_VALUE Rank() const { return CharacterInfo().Rank().value(); };
    CHARACTER_REPUTATION_VALUE Reputation() const { return CharacterInfo().Reputation().value(); };
    float Sympathy() const { return CharacterInfo().Sympathy(); }
protected:
    void ShowCommunity(CHARACTER_COMMUNITY_INDEX community);

    CCharacterInfo* m_pCharacterInfo;
    xr_string m_game_name;

public:
    void renderable_Parts(SceneParts& parts) override;
    void OnItemTake(CInventoryItem* inventory_item) override;

    void OnItemBelt(CInventoryItem* inventory_item, const SInvItemPlace& previous_place) override;
    void OnItemRuck(CInventoryItem* inventory_item, const SInvItemPlace& previous_place) override;
    void OnItemSlot(CInventoryItem* inventory_item, const SInvItemPlace& previous_place) override;

    void OnItemDrop(CInventoryItem* inventory_item, bool just_before_destroy) override;
    void OnItemDropUpdate() override;
    virtual bool use_bolts() const { return (true); }
    virtual void spawn_supplies();

protected:
    shared_str m_item_to_spawn;
    u32 m_ammo_in_box_to_spawn;

public:
    IC const shared_str& item_to_spawn() const { return m_item_to_spawn; }
    IC const u32& ammo_in_box_to_spawn() const { return m_ammo_in_box_to_spawn; }
public:
    virtual bool unlimited_ammo() = 0;
    virtual void on_weapon_shot_start(CWeapon* weapon);
    virtual void on_weapon_shot_update();
    virtual void on_weapon_shot_stop();
    virtual void on_weapon_shot_remove(CWeapon* weapon);
    virtual void on_weapon_hide(CWeapon* weapon);

private:
    TradeTerms m_trade_terms;
    bool m_need_osoznanie_mode;
    bool m_deadbody_can_take;
    bool m_deadbody_closed;
    u32 m_supplied_at{}; // Device.dwTimeGlobal

public:
    TradeTerms& trade_terms() { return m_trade_terms; }
    const TradeTerms& trade_terms() const { return m_trade_terms; }
    // Brings what a section of a trade config lists: `section = how many, how likely each`, times the index of supply
    // of his base. What is missing is added and what is too much goes; of the things sold to him the dearest stay, so
    // many of a kind, unless the file says `life_reset = true` in [trader].
    void buy_supplies(const CInifile& ini, const shared_str& section);
    // What is missing of one kind alone: a caravan has come. False when this is no moment for it.
    bool refill(const CInifile& ini, const shared_str& section, u8 kind);
    // The place of the life (life::Map::places) whose store his shelf is of, 0xffff none; the indices of supply there.
    [[nodiscard]] u16 trade_base() const;
    [[nodiscard]] TradeGoods::Supply supply() const;
    // A thing sold to a trader carries a mark until somebody buys it.
    static void mark_sold(u16 item, bool sold);
    [[nodiscard]] static bool is_sold(u16 item);
    // Things of stories and whatever a module keeps: no delivery and no trade of people touches them.
    [[nodiscard]] static bool is_kept(const CSE_ALifeDynamicObject& thing);
    virtual void on_before_sell(CInventoryItem* item) {}
    virtual void on_before_buy(CInventoryItem* item) {}
    virtual bool can_use_dynamic_lights() { return true; }
    virtual bool use_default_throw_force();
    virtual float missile_throw_force();
    virtual bool use_throw_randomness();
    virtual bool NeedOsoznanieMode() { return m_need_osoznanie_mode; }
    void deadbody_can_take(bool status);
    IC bool deadbody_can_take_status() const { return m_deadbody_can_take; }
    void deadbody_closed(bool status);
    IC bool deadbody_closed_status() const { return m_deadbody_closed; }
};
