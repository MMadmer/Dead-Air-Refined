#pragma once
#include "item/inventory_item.h"
#include "item/item_list.h"

#include <optional>
#include "object/IPlayer.h"
#include "base/alife_space.h"
#include "base/inventory_space.h"

class CGameObject;

class CInventory;
class CInventoryItem;
class CHudItem;
class CActor;
class CInventoryOwner;
class IInventoryHolder;
namespace hands
{
class Director;
}

class CInventorySlot final
{
public:
    bool CanBeActivated() const { return m_bAct; }

    PIItem m_pIItem     = nullptr;
    bool m_bPersistent  = false;
    bool m_bAct         = true;
    bool m_bShut        = false; // a number between the slots that are there
};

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

    PIItem ActiveItem() const { return (m_iActiveSlot == NO_ACTIVE_SLOT) ? nullptr : ItemFromSlot(m_iActiveSlot); }
    PIItem ItemFromSlot(u16 slot) const;
    // The grenade at hand. Dead Air keeps grenades in the slot of the binoculars, a mod may keep them in their own.
    PIItem GrenadeInSlot() const;

    bool Action(u16 cmd, u32 flags);
    void ActiveWeapon(u16 slot);
    void Update();
    // Ищет на поясе аналогичный IItem
    PIItem Same(const PIItem pIItem, bool bSearchRuck) const;
    // Ищет на поясе IItem для указанного слота
    PIItem SameSlot(const u16 slot, PIItem pIItem, bool bSearchRuck) const;
    // The first grenade of the rucksack that belongs in the slot, but for the one given.
    PIItem GrenadeInRuck(u16 slot, const CInventoryItem* besides = nullptr) const;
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

    // False when a module refuses the use.
    bool MayUse(const CInventoryItem& item) const;
    // `asked`: MayUse has allowed it already.
    bool Eat(PIItem pIItem, bool asked = false);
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
    // Somebody who wants the player's hands keeps the item's slot shut (HandsDirector.h).
    bool IsSlotBlocked(PIItem const iitem) const;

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

    // The containers something lies in, in the order of m_all.
    [[nodiscard]] const TIItemContainer& Filled() const;

    // The rounds in the section's boxes: on the belt, and in the ruck too unless the belt alone is asked.
    int Rounds(const shared_str& section, bool belt_only) const;
    void Items_SetCurrentEntityHud(bool current_entity);

    // Whether the player's weapons are loaded from the belt alone.
    static bool AmmoBeltUsed() { return rules().ammo_belt; }

    // The player when it is his; nullptr when it is anybody else's.
    [[nodiscard]] IPlayer* OwnerActor() const;

protected:
    void UpdateDropTasks();
    float SumWeight() const;
    bool IsOfViewEntity() const;

    // What a quick slot uses: the useful items of the section's kind, those in containers too, with the uses left.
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
    mutable TIItemContainer m_filled;
    mutable u32 m_filled_revision{};

    xr_vector<ALife::_OBJECT_ID> m_drop_queue;
    bool m_drop_last_frame{};

private:
    // What the settings say of every inventory, read with the first.
    struct Rules
    {
        Rules();

        float max_weight{};
        float worn_weight{}; // of an item in its slot, the share he feels
        u32 max_belt{};
        bool ammo_belt{};
        TISlotArr slots;
    };
    static Rules& rules();

    // Whose hands this inventory fills: the player's; null for everybody else.
    const hands::Director* Hands() const;
    // Lowers what a slot that was shut holds up, and raises it again once the slot is open.
    void FollowHands();
    void LowerShutSlot(bool at_once);
    void RaisePrevSlot();

    u32 m_hands_seen{}; // the revision of the hands it has followed
    bool m_lowering{}; // the active item is on its way down because its slot is shut
};
