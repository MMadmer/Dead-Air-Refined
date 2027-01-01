// The window of things, of the PDA and of the HUD for scripts. Scripts pass objects, the windows know them by number.

#include "pch_script.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"

#include "interface/GameUI.h"
#include "interface/sources/HudSource.h"
#include "item/InventoryBox.h"
#include "item/InventoryOwner.h"
#include "item/inventory_item.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/script_game_object.h"
#include "xrInterface/Views/Hud/UIMainIngameWnd.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrUICore/TabControl/UITabControl.h"

template <class T>
class enum_dummy {};

namespace
{
CScriptGameObject* object_of(u16 id)
{
    if (id == ui::ItemView::NoObject)
        return nullptr;
    auto* const object = smart_cast<CGameObject*>(Level().Objects.net_Find(id));
    return object ? object->lua_game_object() : nullptr;
}

// Of one who has things: a man, a trader.
u16 owner_number(CScriptGameObject* object)
{
    return object && object->object().cast_inventory_owner() ? object->ID() : ui::PersonView::Nobody;
}

u16 box_number(CScriptGameObject* object)
{
    return object && smart_cast<CInventoryBox*>(&object->object()) ? object->ID() : ui::PersonView::Nobody;
}

// A thing of the bag as the window shows it: not one that is worn or lies on the table of a trade.
bool in_bag(CScriptGameObject* object)
{
    return object && ui::inventory().bag.Find(object->ID());
}

bool to_slot(CUIActorMenu*, CScriptGameObject* object, bool in_place, u16 slot)
{
    return in_bag(object) && !ui::inventory().wear(object->ID(), slot, in_place);
}

bool to_belt(CUIActorMenu*, CScriptGameObject* object, bool /*under the cursor*/)
{
    if (!in_bag(object))
        return false;
    ui::inventory().move(object->ID(), iActorBelt, ui::places::Own);
    return true;
}

void highlight_section(CUIActorMenu* menu, pcstr section, EDDListType list, u16 slot)
{
    menu->HighlightInSlot(list, slot,
        [wanted = shared_str(section)](const ui::ItemView& item) { return item.section == wanted; });
}

void highlight_each(CUIActorMenu* menu, const luabind::functor<bool>& wanted, EDDListType list, u16 slot)
{
    if (!wanted)
        return;
    menu->HighlightInSlot(list, slot,
        [&wanted](const ui::ItemView& item)
        {
            CScriptGameObject* const object = object_of(item.id);
            return object && wanted(object);
        });
}
} // namespace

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
            .def("get_drag_item", +[](CUIActorMenu* self) { return object_of(self->CurrentId()); })
            .def("highlight_section_in_slot", &highlight_section)
            .def("highlight_for_each_in_slot", &highlight_each)
            .def("refresh_current_cell_item", +[](CUIActorMenu*) { ui::inventory().Expire(); })
            .def("IsShown", &CUIActorMenu::IsShown)
            .def("ShowDialog", &CUIActorMenu::ShowDialog)
            .def("HideDialog", &CUIActorMenu::HideDialog)
            .def("ToSlot", &to_slot)
            .def("ToBelt", &to_belt)
            .def("SetMenuMode", &CUIActorMenu::SetMenuMode)
            .def("GetMenuMode", &CUIActorMenu::GetMenuMode)
            .def("GetPartner", +[](CUIActorMenu* self) { return object_of(self->GetPartner()); })
            .def("GetInvBox", +[](CUIActorMenu* self) { return object_of(self->GetInvBox()); })
            .def("SetPartner",
                +[](CUIActorMenu* self, CScriptGameObject* object) { self->SetPartner(owner_number(object)); })
            .def("SetInvBox",
                +[](CUIActorMenu* self, CScriptGameObject* object) { self->SetInvBox(box_number(object)); })
            .def("SetActor",
                +[](CUIActorMenu* self, CScriptGameObject* object) { self->SetActor(owner_number(object)); })
            // The sort and filter row: pane 0 player, 1 loot, 2 trader; category 0 all .. 6 misc.
            .def("sort_items", +[](CUIActorMenu* self, int pane)
            {
                return pane >= 0 && pane < int(EInventoryPane::Count) && self->SortInventoryPane(EInventoryPane(pane));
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
                self->TakeAllFromPartner();
                return true;
            })
            // The hotkeys and the comparison: an action of inventory_hotkeys.xml on the item under the
            // cursor, an item picked or let go, the comparison of the picks.
            .def("run_hotkey_action", +[](CUIActorMenu* self, pcstr action) { return self->RunHotkeyAction(action); })
            .def("pick_item", +[](CUIActorMenu* self, CScriptGameObject* object)
            {
                return object && smart_cast<CInventoryItem*>(&object->object()) && self->PickItem(object->ID());
            })
            .def("picked_count", +[](CUIActorMenu* self) { return self->PickedCount(); })
            .def("clear_picks", +[](CUIActorMenu* self) { self->ClearComparison(); })
            .def("open_comparison", +[](CUIActorMenu* self) { self->OpenComparison(); })
            .def("open_container",
                +[](CUIActorMenu* self, CScriptGameObject* container)
                {
                    if (container)
                        self->OpenContainer(container->ID());
                })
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
        def("get_measured_radiation_time", +[]() { return measured_dose::when(); }),
        def("get_menu_mode", +[](){ return CurrentGameUI()->GetActorMenu().GetMenuMode(); }),
        def("get_maingame", +[](){ return CurrentGameUI()->UIMainIngameWnd; })
    ];
}
