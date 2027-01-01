////////////////////////////////////////////////////////////////////////////
//	Module 		: inventory_item.h
//	Created 	: 24.03.2003
//  Modified 	: 29.01.2004
//	Author		: Victor Reutsky, Yuri Dobronravin
//	Description : Inventory item
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "base/inventory_space.h"
#include "base/hit_immunity.h"
#include "object/item_brief.h"
#include "base/item_def.h"
#include "item/attachable_item.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "xrCommon/xr_deque.h"
#include "xrCommon/xr_smart_pointers.h"
#include "xrEngine/ObjectRef.h"
#include "base/alife_space.h"

class CInventory;
class ItemContents;
struct GameEvent;

enum EHandDependence : u8
{
    hdNone = 0,
    hd1Hand = 1,
    hd2Hand = 2
};

class CSE_Abstract;
class CGameObject;
class CMissile;
class CGrenade;
class CHudItem;
class CWeaponAmmo;
class CWeapon;
class CPhysicsShellHolder;
class NET_Packet;
class CEatableItem;
struct SPHNetState;

class CInventoryOwner;

struct SHit;

class CSE_ALifeInventoryItem;
using mask_inv_num_items = typename CSE_ALifeInventoryItem::mask_num_items;

class CInventoryItem : public CAttachableItem,
                       public CHitImmunity
{
private:
    using inherited = CAttachableItem;

protected:
    // What an item changes of its section's word.
    enum EIIFlags
    {
        FdropManual = (1 << 0),
        FCanTake = (1 << 1),
        FCanTrade = (1 << 2),
        FRuckDefault = (1 << 3),
        FUsingCondition = (1 << 4),
        FAllowSprint = (1 << 5),
        Fuseful_for_NPC = (1 << 6),
        FIsHelperItem = (1 << 7),
    };

    Flags16 m_flags;
    const ItemDef* m_def{ &ItemDef::unknown };

public:
    CInventoryItem();
    virtual ~CInventoryItem();

public:
    virtual void Load(LPCSTR section);
    // What the configuration says of the item's section.
    const ItemDef& Def() const { return *m_def; }

    LPCSTR NameItem() const { return m_def->name().c_str(); }
    LPCSTR NameShort() const { return m_def->name_short().c_str(); }
    const shared_str& ItemDescription() const { return m_def->description(); }
    virtual ItemBrief Brief() const { return {}; }

    virtual void OnEvent(const GameEvent& event);

    virtual bool Useful() const; // !!! Переопределить. (см. в Inventory.cpp)
    virtual bool IsUsingCondition() const { return m_flags.test(FUsingCondition); }
    virtual bool Attach(PIItem pIItem, bool b_send_event) { return false; }
    virtual bool Detach(PIItem pIItem) { return false; }
    //при детаче спаунится новая вещь при заданно названии секции
    virtual bool Detach(const char* item_section_name, bool b_spawn_item);
    virtual bool CanAttach(PIItem pIItem) { return false; }
    virtual bool CanDetach(LPCSTR item_section_name) { return false; }
    virtual EHandDependence HandDependence() const { return hd1Hand; };
    virtual bool IsSingleHanded() const { return true; };
    virtual bool ActivateItem(); // !!! Переопределить. (см. в Inventory.cpp)
    virtual void DeactivateItem(); // !!! Переопределить. (см. в Inventory.cpp)
    virtual bool Action(u16 cmd, u32 flags) { return false; } // true если известная команда, иначе false
    virtual void DiscardState(){};

    virtual void OnH_B_Chield();
    virtual void OnH_A_Chield();
    virtual void OnH_B_Independent(bool just_before_destroy);
    virtual void OnH_A_Independent();

    virtual void save(NET_Packet& output_packet);
    virtual void load(IReader& input_packet);
    virtual bool net_SaveRelevant() { return true; }
    virtual void render_item_ui(){}; // when in slot & query return TRUE
    virtual bool render_item_ui_query() { return false; }; // when in slot
    virtual void UpdateCL();

    virtual void Hit(SHit* pHDS);

    BOOL GetDropManual() const { return m_flags.test(FdropManual); }
    void SetDropManual(BOOL val);

    BOOL IsInvalid() const;

    bool IsQuestItem() const { return m_def->quest_item; }
    bool IgnoresSlotsBlocked() const { return m_def->ignores_slots_blocked; }
    bool CanShow() const { return !m_def->system_item; }
    bool CanStack() const { return !m_def->no_stack; }
    // Of the item and all that lies in it.
    u32 Cost() const;
    float Weight() const;
    // Of the item alone.
    virtual u32 OwnCost() const { return m_cost; }
    virtual float OwnWeight() const { return m_weight; }
    void SetWeight(float w)
    {
        m_weight = w;
        WeightChanged();
    }

    // Whatever makes Weight() answer another number says so.
    void WeightChanged() const;
    // Less or more of the item is left: the rounds in a box, the uses, what lies inside.
    void AmountChanged() const;

public:
    CInventory* m_pInventory{};
    shared_str m_section_id;
    // The item's numbers among all the items of the inventory and among those of the ruck or the belt.
    u32 m_number{};
    u32 m_place_number{};

    SInvItemPlace m_ItemCurrPlace;

    // Null for an item that is no container (item/item_container.h).
    const ItemContents* Contents() const { return m_contents.get(); }
    // The item it lies in, null when it lies in none; it is in no inventory itself then.
    CInventoryItem* Container() const { return m_container; }

    virtual void OnMoveToSlot(const SInvItemPlace& prev){};
    virtual void OnMoveToBelt(const SInvItemPlace& prev){};
    virtual void OnMoveToRuck(const SInvItemPlace& prev){};

    Irect GetInvGridRect() const;
    const Irect& GetUpgrIconRect() const { return m_def->upgrade_icon; }
    const Frect& GetKillMsgRect() const { return m_def->kill_message; }
    //---------------------------------------------------------------------
    IC float GetCondition() const { return m_fCondition; }
    virtual float GetConditionToShow() const { return GetCondition(); }
    IC void SetCondition(float val) { m_fCondition = val; }
    // The item as if new, for one read by a hint: full condition, and a weapon without faults or
    // fouling. Begin and End go round that read and nothing in between saves or sends the item.
    virtual void BeginPristineView()
    {
        m_pristine_condition = m_fCondition;
        m_fCondition = 1.0f;
    }
    virtual void EndPristineView() { m_fCondition = m_pristine_condition; }
    void ChangeCondition(float fDeltaCondition);
    void DrainCondition(float deltaSeconds);
    bool GetDrainCondition() const { return m_def->condition_drain > 0.f; }

    u16 BaseSlot() const { return m_ItemCurrPlace.base_slot_id; }
    u16 CurrSlot() const { return m_ItemCurrPlace.slot_id; }
    u16 CurrPlace() const { return m_ItemCurrPlace.type; }
    bool Belt() const;
    bool RuckDefault() { return !!m_flags.test(FRuckDefault); }
    virtual bool CanTake() const { return !!m_flags.test(FCanTake); }
    // Whether the player's hands find it without his pointing at it.
    [[nodiscard]] virtual bool IsTakenByReach() const { return CanTake(); }
    bool CanTrade() const;
    void AllowTrade() { m_flags.set(FCanTrade, m_def->can_trade); };
    void DenyTrade() { m_flags.set(FCanTrade, FALSE); };
    virtual bool IsNecessaryItem(CInventoryItem* item);
    virtual bool IsNecessaryItem(const shared_str& item_sect) { return false; };
protected:
    u32 m_cost;
    float m_weight;
    float m_fCondition{ 1.0f };
    float m_pristine_condition{ 1.0f };

protected:
    ALife::_TIME_ID m_dwItemIndependencyTime;

    float m_fControlInertionFactor{ 1.0f };

public:
    virtual void net_Export(NET_Packet& P); // export to server
    // What the entity has to keep of the item besides its update.
    virtual void TellEntity(CSE_Abstract& entity) const;

public:
    virtual void activate_physic_shell();
    virtual bool has_network_synchronization() const;

    virtual bool NeedToDestroyObject() const;
    virtual ALife::_TIME_ID TimePassedAfterIndependant() const;

    virtual bool IsSprintAllowed() const { return !!m_flags.test(FAllowSprint); };
    virtual float GetControlInertionFactor() const { return m_fControlInertionFactor; };
    virtual void UpdateXForm();

protected:

public:
    virtual bool net_Spawn(CSE_Abstract* DC);
    virtual void net_Destroy();
    virtual void reinit();
    virtual bool can_kill() const;
    virtual CInventoryItem* can_kill(CInventory* inventory) const;
    virtual const CInventoryItem* can_kill(const xr_vector<ObjectRef<const CGameObject>>& items) const;
    virtual CInventoryItem* can_make_killing(const CInventory* inventory) const;
    virtual bool ready_to_kill() const;
    IC bool useful_for_NPC() const;

public:
    virtual IFactoryObject* _construct();
    IC CPhysicsShellHolder& object() const
    {
        VERIFY(m_object);
        return (*m_object);
    }
    u16 object_id() const;
    u16 parent_id() const;
    virtual void on_activate_physic_shell() { R_ASSERT2(0, "failed call of virtual function!"); }
    virtual void modify_holder_params(float& range, float& fov) const;

protected:
    // The character in whose inventory the item is, null when it is in nobody's.
    CInventoryOwner* inventory_owner() const;

    // The model the object is made with.
    LPCSTR FirstModel(const CSE_Abstract& entity, LPCSTR own);

private:
    friend class ItemContents;

    CPhysicsShellHolder* m_object;
    xr_unique_ptr<ItemContents> m_contents;
    CInventoryItem* m_container{};

public:
    virtual CInventoryItem* cast_inventory_item() { return this; }
    virtual CAttachableItem* cast_attachable_item() { return this; }
    virtual CPhysicsShellHolder* cast_physics_shell_holder() { return 0; }
    virtual CEatableItem* cast_eatable_item() { return 0; }
    virtual CWeapon* cast_weapon() { return 0; }
    virtual CMissile* cast_missile() { return 0; }
    virtual CGrenade* cast_grenade() { return nullptr; }
    virtual CHudItem* cast_hud_item() { return 0; }
    virtual CWeaponAmmo* cast_weapon_ammo() { return 0; }
    virtual CGameObject* cast_game_object() { return 0; }
    ////////// upgrades //////////////////////////////////////////////////
public:
    using Upgrades_type = xr_vector<shared_str>;

protected:
    Upgrades_type m_upgrades;

public:
    IC bool has_any_upgrades() { return (m_upgrades.size() != 0); }
    bool has_upgrade(const shared_str& upgrade_id) const;
    bool has_upgrade_group(const shared_str& upgrade_group_id) const;
    bool has_upgrade_group_by_upgrade_id(const shared_str& upgrade_id) const;
    void add_upgrade(const shared_str& upgrade_id, bool loading);
    bool get_upgrades_str(string2048& res) const;
    Upgrades_type get_upgrades() { return m_upgrades; } //Alundaio

    bool equal_upgrades(Upgrades_type const& other_upgrades) const;

    // Whether the section has something for the item; changes nothing.
    bool verify_upgrade(LPCSTR section);
    bool install_upgrade(LPCSTR section);
    void pre_install_upgrade(LPCSTR section);

    IC Upgrades_type const& upgardes() const;

protected:
    virtual void net_Spawn_install_upgrades(CSE_Abstract* DC);
    virtual bool install_upgrade_impl(LPCSTR section, bool test);

    template <typename T>
    IC static bool process_if_exists(
        pcstr section, pcstr name, T (CInifile::*method)(pcstr, pcstr) const, T& value, bool test);

    template <typename T>
    IC static bool process_if_exists_set(
        pcstr section, pcstr name, T (CInifile::*method)(pcstr, pcstr) const, T& value, bool test);


public:
    IC bool is_helper_item() { return !!m_flags.test(FIsHelperItem); }
    IC void set_is_helper(bool is_helper) { m_flags.set(FIsHelperItem, is_helper); }
}; // class CInventoryItem

#include "item/inventory_item_inline.h"

// What a quest needs stays where it lies: telekinesis would throw it out of reach.
inline bool is_quest_item(IGameObject* object)
{
    const CInventoryItem* item = object ? object->cast_inventory_item() : nullptr;
    return item && item->IsQuestItem();
}
