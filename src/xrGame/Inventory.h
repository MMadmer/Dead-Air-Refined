#pragma once
#include "inventory_item.h"
#include "item_list.h"

#include <optional>

class CInventory;
class CInventoryItem;
class CHudItem;
class CActor;
class CInventoryOwner;
class IInventoryHolder;

class CInventorySlot final
{
public:
    bool CanBeActivated() const { return m_bAct; }

    PIItem m_pIItem     = nullptr;
    bool m_bPersistent  = false;
    bool m_bAct         = true;
};

class priority_group
{
public:
    priority_group();
    void init_group(shared_str const& game_section, shared_str const& line);
    bool is_item_in_group(shared_str const& section_name) const;

private:
    xr_set<shared_str> m_sections;
}; // class priority_group

using TISlotArr = xr_vector<CInventorySlot>;

class CInventory
{
public:
    explicit CInventory(IInventoryHolder& holder);
    virtual ~CInventory();
    CInventory(const CInventory&) = delete;
    CInventory& operator=(const CInventory&) = delete;

    // The settings were read again.
    static void RereadRules();

    float TotalWeight() const;

    void Take(CGameObject* pObj, bool bNotActivate, bool strict_placement);
    // if just_before_destroy is true, then activate will be forced (because deactivate message will not deliver)
    bool DropItem(CGameObject* pObj, bool just_before_destroy, bool dont_create_shell);
    void Clear();
    // An item may go without having been dropped.
    // The item goes for good, by its own word.
    void Forget(PIItem pIItem);

    IC u16 FirstSlot() const { return KNIFE_SLOT; }
    IC u16 LastSlot() const { return m_iLastSlot; } // not "end"
    IC bool SlotIsPersistent(u16 slot_id) const
    {
        return slot_id < m_slots.size() && m_slots[slot_id].m_bPersistent;
    }
    bool Slot(u16 slot_id, PIItem pIItem, bool bNotActivate = false, bool strict_placement = false);
    bool Belt(PIItem pIItem, bool strict_placement = false);
    bool Ruck(PIItem pIItem, bool strict_placement = false);
    bool RepackBelt();

    bool InSlot(const CInventoryItem* pIItem) const;
    bool InBelt(const CInventoryItem* pIItem) const;
    bool InRuck(const CInventoryItem* pIItem) const;

    bool CanPutInSlot(PIItem pIItem, u16 slot_id) const;
    bool CanPutInBelt(PIItem pIItem) const;
    bool CanPutInRuck(PIItem pIItem) const;

    bool CanTakeItem(CInventoryItem* inventory_item) const;

    void Activate(u16 slot, /*EActivationReason reason=eGeneral, */ bool bForce = false);

    xr_vector<shared_str> m_available_grenade_types;
    bool m_isActivatingNextGrenade;
    bool HasNextGrenade() { return m_available_grenade_types.size() > 1; };
    PIItem GetNextGrenade();
    bool ActivateNextGrenade();
    void ActivateNextGrenadeDeffered();

    static u32 const qs_priorities_count = 5;
    PIItem GetNextItemInActiveSlot(u8 const priority_value, bool ignore_ammo);
    bool ActivateNextItemInActiveSlot();
    static const priority_group& GetPriorityGroup(u8 const priority_value, u16 slot);

    PIItem ActiveItem() const { return (m_iActiveSlot == NO_ACTIVE_SLOT) ? nullptr : ItemFromSlot(m_iActiveSlot); }
    PIItem ItemFromSlot(u16 slot) const;

    bool Action(u16 cmd, u32 flags);
    void ActiveWeapon(u16 slot);
    void Update();
    // Ищет на поясе аналогичный IItem
    PIItem Same(const PIItem pIItem, bool bSearchRuck) const;
    // Ищет на поясе IItem для указанного слота
    PIItem SameSlot(const u16 slot, PIItem pIItem, bool bSearchRuck) const;
    // Ищет на поясе или в рюкзаке IItem с указанным именем (cName())
    PIItem Get(const shared_str& section, bool bSearchRuck) const;
    PIItem GetAny(const shared_str& section) const; // search both (ruck and belt)
    // Quick slots: any item of the section's kind (multi-use items are one section per uses left), the one with
    // the fewest uses first, and how many of the kind are carried.
    PIItem GetQuick(const shared_str& section) const;
    u32 QuickCount(const shared_str& section) const;
    PIItem item(CLASS_ID cls_id) const;

    // How many items of the section the ruck holds, or the whole inventory.
    u32 dwfGetSameItemCount(const shared_str& section, bool SearchAll = false) const;

    u32 dwfGetObjectCount() const { return m_all.size(); }
    PIItem tpfGetObjectByIndex(int iIndex) const;
    PIItem GetItemFromInventory(const shared_str& section) const;

    bool Eat(PIItem pIItem);
    // The item is thrown out with the next update.
    void DropLater(PIItem pIItem);

    IC u16 GetActiveSlot() const { return m_iActiveSlot; }
    void SetPrevActiveSlot(u16 ActiveSlot) { m_iPrevActiveSlot = ActiveSlot; }
    u16 GetPrevActiveSlot() const { return m_iPrevActiveSlot; }
    IC u16 GetNextActiveSlot() const { return m_iNextActiveSlot; }
    void SetActiveSlot(u16 ActiveSlot) { m_iActiveSlot = m_iNextActiveSlot = ActiveSlot; }
    bool IsSlotsUseful() const { return m_bSlotsUseful; }
    void SetSlotsUseful(bool slots_useful) { m_bSlotsUseful = slots_useful; }
    bool IsBeltUseful() const { return m_bBeltUseful; }
    void SetBeltUseful(bool belt_useful) { m_bBeltUseful = belt_useful; }
    void SetSlotsBlocked(u16 mask, bool bBlock);

    void BlockSlot(u16 slot_id);
    void UnblockSlot(u16 slot_id);
    // Zero every block counter (a scene that could not pair its hide/restore) and bring the
    // previous slot back.
    void UnblockAllSlots();
    bool IsSlotBlocked(PIItem const iitem) const;
    // How many owners are holding this slot down. A blocked slot is a refcount with several
    // owners - a ladder, a car, the death effector, a bloodsucker, a script scene - and when the
    // hands stay empty this is the first number worth seeing (qa_hands_state).
    u8 BlockedCount(u16 slot_id) const
    {
        return (slot_id < m_blocked_slots.size()) ? m_blocked_slots[slot_id] : u8(0);
    }

    // Read by anybody, changed by the inventory alone.
    ItemList<CInventoryItem, &CInventoryItem::m_number> m_all;
    ItemList<CInventoryItem, &CInventoryItem::m_place_number> m_ruck, m_belt;

protected:
    TISlotArr m_slots;

public:
    //возвращает все кроме PDA в слоте и болта
    void AddAvailableItems(TIItemContainer& items_container, bool for_trade, bool bOverride = false) const;

    float GetMaxWeight() const { return m_fMaxWeight; }
    void SetMaxWeight(float weight) { m_fMaxWeight = weight; }
    u32 BeltWidth() const;
    u32 BeltMaxWidth() const;

    IInventoryHolder& GetHolder() const { return m_holder; }
    // The character who holds the items, null for a box or a vehicle.
    CInventoryOwner* GetOwner() const;

    // Another number after every change of the items, their places and their amounts; no two inventories share one,
    // and none is 0.
    u32 Revision() const { return m_revision; }
    void InvalidateState() noexcept;
    void InvalidateWeight() noexcept { m_total_weight.reset(); }

    // The rounds in the section's boxes: on the belt, and in the ruck too unless the belt alone is asked.
    int Rounds(const shared_str& section, bool belt_only) const;
    void Items_SetCurrentEntityHud(bool current_entity);

    // Whether the player's weapons are loaded from the belt alone.
    static bool AmmoBeltUsed() { return rules().ammo_belt; }

protected:
    void UpdateDropTasks();
    float SumWeight() const;

    CActor* OwnerActor() const;
    bool IsOfViewEntity() const;

    // What a quick slot uses: the useful items of the section's kind on the belt and in the ruck, with the uses left.
    template <typename Visitor>
    void ForEachQuick(const shared_str& section, Visitor&& visitor) const;

    // Активный слот и слот который станет активным после смены
    //значения совпадают в обычном состоянии (нет смены слотов)
    u16 m_iActiveSlot{ NO_ACTIVE_SLOT };
    u16 m_iNextActiveSlot{ NO_ACTIVE_SLOT };
    u16 m_iPrevActiveSlot{ NO_ACTIVE_SLOT };
    u16 m_iLastSlot;

    IInventoryHolder& m_holder;

    //флаг, показывающий наличие пояса в инвенторе
    bool m_bBeltUseful{ false };
    //флаг, допускающий использование слотов
    bool m_bSlotsUseful{ true };

    // максимальный вес инвентаря
    float m_fMaxWeight;
    // Empty until somebody asks for the weight after a change.
    mutable std::optional<float> m_total_weight;

    // Максимальное кол-во объектов на поясе
    u32 m_iMaxBelt;

    u32 m_revision{};

    struct CountedRounds
    {
        shared_str section;
        bool belt_only;
        int count;
    };
    // What was asked since the items changed.
    mutable xr_vector<CountedRounds> m_rounds;
    mutable u32 m_rounds_revision{};

    xr_vector<ALife::_OBJECT_ID> m_drop_queue;
    bool m_drop_last_frame{};

    void SendActionEvent(u16 cmd, u32 flags);

private:
    // What the settings say of every inventory, read with the first.
    struct Rules
    {
        Rules();

        float max_weight{};
        u32 max_belt{};
        bool ammo_belt{};
        TISlotArr slots;
        priority_group groups[qs_priorities_count];
    };
    static Rules& rules();

    using except_next_items_t = xr_set<PIItem>;
    except_next_items_t m_next_items_exceptions;
    u32 m_next_item_iteration_time{};

    xr_vector<u8> m_blocked_slots;
    bool IsSlotBlocked(u16 slot_id) const;
    void TryActivatePrevSlot();
    void TryDeactivateActiveSlot();
};
