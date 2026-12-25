////////////////////////////////////////////////////////////////////////////
//	Module 		: UIActorMenu_script.cpp
//	Created 	: 18.04.2008
//	Author		: Evgeniy Sokolov
//	Description : UI ActorMenu script implementation
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "interface/ui/UIActorMenu.h"
#include "interface/ui/UIActorStateInfo.h"
#include "interface/ui/UIPdaWnd.h"
#include "item/inventory_item.h"
#include "item/InventoryBox.h"
#include "interface/ui/UICellItem.h"
#include "object/script_game_object.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrUICore/TabControl/UITabControl.h"
#include "interface/ui/UIMainIngameWnd.h"
#include "item/eatable_item.h"
#include "item/Weapon.h"
#include "item/attachment_owner.h"
#include "object/GameObject.h"
#include "interface/GameUI.h"
#include "item/InventoryOwner.h"
#include "interface/ui/UIDialogWnd.h"
#include "object/character_info.h"
#include "base/inventory_space.h"
#include "xrUICore/Windows/UIWindow.h"

namespace
{
constexpr u32 weaponConditionMagazineRemoved = 1u << 26;

u32 get_weapon_condition(PIItem item)
{
    CWeapon* weapon = smart_cast<CWeapon*>(item);
    return weapon ? weapon->GetConditionType() : 0;
}
}

void CUIActorMenu::TryRepairItem(CUIWindow* w, void* d)
{
    PIItem item = get_upgrade_item();
    if (!item)
    {
        return;
    }
    const u32 conditionType = get_weapon_condition(item);
    const u32 repairableCondition = conditionType & ~weaponConditionMagazineRemoved;
    if (item->GetCondition() > 0.99f && repairableCondition == 0)
    {
        return;
    }
    LPCSTR item_name = item->m_section_id.c_str();

    CEatableItem* EItm = smart_cast<CEatableItem*>(item);
    if (EItm)
    {
        bool allow_repair = !!READ_IF_EXISTS(pSettings, r_bool, item_name, "allow_repair", false);
        if (!allow_repair)
            return;
    }

    LPCSTR partner = m_pPartnerInvOwner->CharacterInfo().Profile().c_str();

    luabind::functor<bool> funct;
    R_ASSERT2(GEnv.ScriptEngine->functor("inventory_upgrades.can_repair_item", funct),
        make_string("Failed to get functor <inventory_upgrades.can_repair_item>, item = %s", item_name));
    bool can_repair = funct(item_name, item->GetCondition(), conditionType, partner);

    luabind::functor<LPCSTR> funct2;
    R_ASSERT2(GEnv.ScriptEngine->functor("inventory_upgrades.question_repair_item", funct2),
        make_string("Failed to get functor <inventory_upgrades.question_repair_item>, item = %s", item_name));
    LPCSTR question = funct2(item_name, item->GetCondition(), conditionType, can_repair, partner);

    if (can_repair)
    {
        m_repair_mode = true;
        CallMessageBoxYesNo(question);
    }
    else
        CallMessageBoxOK(question);
}

void CUIActorMenu::RepairEffect_CurItem()
{
    PIItem item = CurrentIItem();
    if (!item)
    {
        return;
    }
    LPCSTR item_name = item->m_section_id.c_str();

    luabind::functor<void> funct;
    if (GEnv.ScriptEngine->functor("inventory_upgrades.effect_repair_item", funct))
        funct(item_name, item->GetCondition());

    item->SetCondition(1.0f);
    SeparateUpgradeItem();
    CUICellItem* itm = CurrentItem();
    if (itm)
        itm->UpdateConditionProgressBar();
}

bool CUIActorMenu::CanUpgradeItem(PIItem item)
{
    VERIFY(item && m_pPartnerInvOwner);
    LPCSTR item_name = item->m_section_id.c_str();
    LPCSTR partner = m_pPartnerInvOwner->CharacterInfo().Profile().c_str();

    luabind::functor<bool> funct;
    R_ASSERT2(GEnv.ScriptEngine->functor("inventory_upgrades.can_upgrade_item", funct),
        make_string("Failed to get functor <inventory_upgrades.can_upgrade_item>, item = %s, mechanic = %s", item_name,
            partner));

    return funct(item_name, partner);
}

void CUIActorMenu::CurModeToScript()
{
    int mode = (int)m_currMenuMode;
    luabind::functor<void> funct;
    if (GEnv.ScriptEngine->functor("actor_menu.actor_menu_mode", funct))
        funct(mode);
}

template<class T>
class enum_dummy {};

namespace
{
CScriptGameObject* GetActorMenuPartner(CUIActorMenu* menu)
{
    const auto partner = menu->GetPartner();
    if (!partner)
        return nullptr;

    const auto object = partner->cast_game_object();
    return object ? object->lua_game_object() : nullptr;
}

CScriptGameObject* GetActorMenuInventoryBox(CUIActorMenu* menu)
{
    const auto box = menu->GetInvBox();
    return box ? box->lua_game_object() : nullptr;
}

void SetActorMenuPartner(CUIActorMenu* menu, CScriptGameObject* object)
{
    menu->SetPartner(object ? object->object().cast_inventory_owner() : nullptr);
}

void SetActorMenuInventoryBox(CUIActorMenu* menu, CScriptGameObject* object)
{
    menu->SetInvBox(object ? smart_cast<CInventoryBox*>(&object->object()) : nullptr);
}

void SetActorMenuActor(CUIActorMenu* menu, CScriptGameObject* object)
{
    menu->SetActor(object ? object->object().cast_inventory_owner() : nullptr);
}
}

void CUIActorMenu::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<enum_dummy<EDDListType>>("EDDListType")
            .enum_("EDDListType")
            [
                value("iActorBag", int(EDDListType::iActorBag)),
                value("iActorBelt", int(EDDListType::iActorBelt)),
                value("iActorSlot", int(EDDListType::iActorSlot)),
                value("iActorTrade", int(EDDListType::iActorTrade)),
                value("iDeadBodyBag", int(EDDListType::iDeadBodyBag)),
                value("iInvalid", int(EDDListType::iInvalid)),
                value("iPartnerTrade", int(EDDListType::iPartnerTrade)),
                value("iPartnerTradeBag", int(EDDListType::iPartnerTradeBag)),
                value("iQuickSlot", int(EDDListType::iQuickSlot)),
                value("iTrashSlot", int(EDDListType::iTrashSlot))
            ],

        class_<CUIActorMenu, CUIDialogWnd>("CUIActorMenu")
            .def(constructor<>())
            .def("get_drag_item", &CUIActorMenu::GetCurrentItemAsGameObject)
            .def("highlight_section_in_slot", &CUIActorMenu::HighlightSectionInSlot)
            .def("highlight_for_each_in_slot", &CUIActorMenu::HighlightForEachInSlot)
            .def("refresh_current_cell_item", &CUIActorMenu::RefreshCurrentItemCell)
            .def("IsShown", &CUIActorMenu::IsShown)
            .def("ShowDialog", &CUIActorMenu::ShowDialog)
            .def("HideDialog", &CUIActorMenu::HideDialog)
            .def("ToSlot", &CUIActorMenu::ToSlotScript)
            .def("ToBelt", &CUIActorMenu::ToBeltScript)
            .def("SetMenuMode", &CUIActorMenu::SetMenuMode)
            .def("GetMenuMode", &CUIActorMenu::GetMenuMode)
            .def("GetPartner", &GetActorMenuPartner)
            .def("GetInvBox", &GetActorMenuInventoryBox)
            .def("SetPartner", &SetActorMenuPartner)
            .def("SetInvBox", &SetActorMenuInventoryBox)
            .def("SetActor", &SetActorMenuActor)
            // The sort and filter row: pane 0 player, 1 loot, 2 trader; category 0 all .. 6 misc.
            .def("sort_items", +[](CUIActorMenu* self, int pane)
            {
                return pane >= 0 && pane <= int(EInventoryPane::Trader) && self->SortInventoryPane(EInventoryPane(pane));
            })
            .def("set_item_filter", +[](CUIActorMenu* self, int category)
            {
                self->SetItemFilter(category >= 0 && category < int(EItemCategory::Count) ?
                    EItemCategory(category) : EItemCategory::All);
            })
            .def("get_item_filter", +[](CUIActorMenu* self) { return int(self->GetItemFilter()); })
            // The loot window's Take All: under a filter only what the grid shows.
            .def("take_all", +[](CUIActorMenu* self)
            {
                if (self->GetMenuMode() != mmDeadBodySearch)
                    return false;
                self->TakeAllFromPartner(nullptr, nullptr);
                return true;
            })
            // The hotkeys and the comparison: an action of inventory_hotkeys.xml on the item under the
            // cursor, an item picked or let go, the comparison of the picks.
            .def("run_hotkey_action", +[](CUIActorMenu* self, pcstr action) { return self->RunHotkeyAction(action); })
            .def("pick_item", +[](CUIActorMenu* self, CScriptGameObject* object)
            {
                return object && self->PickItem(smart_cast<CInventoryItem*>(&object->object()));
            })
            .def("picked_count", +[](CUIActorMenu* self) { return self->PickedCount(); })
            .def("clear_picks", +[](CUIActorMenu* self) { self->ClearComparison(); })
            .def("open_comparison", +[](CUIActorMenu* self) { self->OpenComparison(); })
            .def("show_hotkeys", +[](CUIActorMenu* self, bool show) { self->ShowHotkeysPanel(show); }),

        class_<CUIPdaWnd, CUIDialogWnd>("CUIPdaWnd")
            .def(constructor<>())
            .def("IsShown", &CUIPdaWnd::IsShown)
            .def("ShowDialog", &CUIPdaWnd::ShowDialog)
            .def("HideDialog", &CUIPdaWnd::HideDialog)
            .def("SetActiveSubdialog", +[](CUIPdaWnd* self, pcstr section) { self->SetActiveSubdialog(section); })
            .def("SetActiveDialog", &CUIPdaWnd::SetActiveDialog)
            .def("GetActiveDialog", &CUIPdaWnd::GetActiveDialog)
            .def("GetActiveSection", &CUIPdaWnd::GetActiveSection)
            .def("GetTabControl", &CUIPdaWnd::GetTabControl)
    ];

    module(luaState, "ActorMenu")
    [
        def("get_pda_menu", +[](){ return &CurrentGameUI()->GetPdaMenu(); }),
        def("get_actor_menu", +[](){ return &CurrentGameUI()->GetActorMenu(); }),
        // the dose a dosimeter measured last (the actor's radiation, 0..1; below zero: none) and when
        def("set_measured_radiation", +[](float radiation, pcstr when) { measured_dose::set(radiation, when); }),
        def("get_measured_radiation", +[]() { return measured_dose::value(); }),
        def("get_menu_mode", +[](){ return CurrentGameUI()->GetActorMenu().GetMenuMode(); }),
        def("get_maingame", +[](){ return CurrentGameUI()->UIMainIngameWnd; })
    ];
}
