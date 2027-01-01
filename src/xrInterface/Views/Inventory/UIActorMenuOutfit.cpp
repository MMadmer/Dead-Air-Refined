// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIActorMenuOutfit.h"

#include "xrInterface/Views/Hud/UIActorStateInfo.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Inventory/UIActorMenuTools.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UIDragDropReferenceList.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

#include <ranges>

CActorMenuOutfit::CActorMenuOutfit(CUIActorMenu& menu, CUIXml& xml) : m_menu(menu)
{
    using Menu = CUIActorMenu;
    struct SPlace
    {
        CUIActorMenu::eActorMenuListType id;
        pcstr node, wear, light, cover;
        bool required;
    };
    constexpr SPlace places[] = {
        {Menu::eInventoryKnifeList, "dragdrop_knife", "progess_bar_knife", "knife_highlight", nullptr, false},
        {Menu::eInventoryPistolList, "dragdrop_pistol", "progess_bar_weapon1", "inv_slot2_highlight", nullptr, true},
        {Menu::eInventoryAutomaticList, "dragdrop_automatic", "progess_bar_weapon2", "inv_slot3_highlight", nullptr,
            true},
        {Menu::eInventorySidearmList, "dragdrop_sidearm", "progess_bar_sidearm", "sidearm_highlight", nullptr, false},
        {Menu::eInventoryBinocularList, "dragdrop_binocular", nullptr, "binocular_slot_highlight", nullptr, false},
        {Menu::eInventoryGrenadeList, "dragdrop_grenade", nullptr, "grenade_slot_highlight", nullptr, false},
        {Menu::eInventoryOutfitList, "dragdrop_outfit", "progess_bar_outfit", "outfit_slot_highlight", nullptr, true},
        {Menu::eInventoryHelmetList, "dragdrop_helmet", "progess_bar_helmet", "helmet_slot_highlight", "helmet_over",
            false},
        {Menu::eInventoryBackpackList, "dragdrop_backpack", "progess_bar_backpack", "backpack_slot_highlight",
            "backpack_over", false},
        {Menu::eInventoryBeltList, "dragdrop_belt", nullptr, "artefact_slot_highlight", "belt_list_over", true},
        {Menu::eInventoryDetectorList, "dragdrop_detector", nullptr, "detector_slot_highlight", nullptr, true},
    };
    for (const SPlace& place : places)
        menu.CreateList(xml, place.id, place.node, place.required, place.wear, place.light, place.cover);

    // The nodes of a place of a module are named after it; without them its thing lies in the bag.
    int extra = Menu::eExtraList;
    for (const ui::ExtraPlace& place : ui::inventory().extra_places | std::views::take(Menu::eListCount - Menu::eExtraList))
    {
        string256 node, wear, light;
        strconcat(node, "dragdrop_", place.name.c_str());
        strconcat(wear, "progess_bar_", place.name.c_str());
        strconcat(light, place.name.c_str(), "_highlight");
        menu.CreateList(xml, Menu::eActorMenuListType(extra++), node, false, wear, light);
    }

    // Closed by what is worn, these two have no cells, and get them back.
    for (const auto id : {Menu::eInventoryHelmetList, Menu::eInventoryBackpackList})
    {
        if (CUIDragDropListEx* const list = menu.m_pLists[id])
            list->SetMaxCellsCapacity(Ivector2(list->CellsCapacity()));
    }

    menu.m_pQuickSlot = UIHelper::CreateDragDropReferenceList(xml, "dragdrop_quick_slots", &menu, false);
    if (CUIDragDropReferenceList* const quick = menu.m_pQuickSlot)
    {
        quick->Initialize("quick_slot%d_text", "quick_use_str_%d", &xml);
        const Fvector2 spacing{xml.ReadAttribFlt("quick_slot_highlight", 0, "dx", 0.0f),
            xml.ReadAttribFlt("quick_slot_highlight", 0, "dy", 0.0f)};
        quick->SetHighlighter(UIHelper::CreateStatic(xml, "quick_slot_highlight", nullptr, false), spacing);
        menu.BindDragDropListEvents(quick, menu.m_gates[CUIActorMenu::eListCount]);
    }

    m_state = xr_new<ui_actor_state_wnd>();
    m_state->SetAutoDelete(true);
    m_state->init_from_xml(xml, "actor_state_info");
    menu.AttachChild(m_state);
}

void CActorMenuOutfit::ReadBench(CUIXml& xml)
{
    using Menu = CUIActorMenu;
    constexpr std::pair<Menu::eActorMenuListType, pcstr> nodes[] = {{Menu::eInventoryKnifeList, "dragdrop_knife"},
        {Menu::eInventoryPistolList, "dragdrop_pistol"}, {Menu::eInventoryAutomaticList, "dragdrop_automatic"},
        {Menu::eInventorySidearmList, "dragdrop_sidearm"}, {Menu::eInventoryBinocularList, "dragdrop_binocular"},
        {Menu::eInventoryGrenadeList, "dragdrop_grenade"}, {Menu::eInventoryBackpackList, "dragdrop_backpack"},
        {Menu::eInventoryOutfitList, "dragdrop_outfit"}, {Menu::eInventoryHelmetList, "dragdrop_helmet"},
        {Menu::eInventoryBeltList, "dragdrop_belt"}, {Menu::eInventoryDetectorList, "dragdrop_detector"},
        {Menu::eInventoryBagList, "dragdrop_bag"}};
    for (const auto& [id, node] : nodes)
        ReadGrid(xml, m_menu.m_pLists[id], node);
    int extra = Menu::eExtraList;
    for (const ui::ExtraPlace& place : ui::inventory().extra_places | std::views::take(Menu::eListCount - Menu::eExtraList))
    {
        string256 node;
        strconcat(node, "dragdrop_", place.name.c_str());
        ReadGrid(xml, m_menu.m_pLists[extra++], node);
    }
    if (constexpr pcstr tools = "workshop:inventory_tools"; xml.NavigateToNode(tools, 0))
    {
        const auto real = [&](pcstr name) { return xml.ReadAttribFlt(tools, 0, name); };
        m_bench_tools = Frect().set(real("x"), real("y"), real("x") + real("width"), real("y") + real("height"));
    }
}

void CActorMenuOutfit::ReadGrid(CUIXml& xml, CUIDragDropListEx* const list, const pcstr node)
{
    if (!list)
        return;

    const CUIProgressBar* const wear = list->GetConditionIndicator();
    const CUIStatic* const number = wear ? wear->Percent() : nullptr;
    const SPlace usual{.at = list->GetWndPos(), .size = list->GetWndSize(),
        .wear = wear ? wear->GetWndPos() : Fvector2{0.f, 0.f},
        .percent = number ? number->GetWndPos() : Fvector2{0.f, 0.f}, .cell = list->CellSize(),
        .cells = list->CellsCapacity(), .upright = list->GetVerticalPlacement()};
    std::optional<SPlace> bench;
    string256 path;
    strconcat(path, "workshop:", node);
    if (xml.NavigateToNode(path, 0))
    {
        const auto real = [&](pcstr name) { return xml.ReadAttribFlt(path, 0, name); };
        const auto whole = [&](pcstr name, int otherwise) { return xml.ReadAttribInt(path, 0, name, otherwise); };
        SPlace& place = bench.emplace(SPlace{.at = {real("x"), real("y")}, .size = {real("width"), real("height")},
            .cell = {whole("cell_width", usual.cell.x), whole("cell_height", usual.cell.y)},
            .cells = {whole("cols_num", usual.cells.x), whole("rows_num", usual.cells.y)},
            .upright = whole("vertical_placement", 0) != 0});
        if (wear)
        {
            // The scale stands in the list or beside it, in the window both lie in.
            const bool within = wear->GetParent() == list;
            const Fvector2 was = within ? Fvector2{0.f, 0.f} : usual.at, now = within ? Fvector2{0.f, 0.f} : place.at;
            place.wear = {now.x + (place.size.x - wear->GetWidth()) * 0.5f,
                now.y + place.size.y - (usual.size.y - (usual.wear.y - was.y))};
        }
        // The places are narrower there: the number stands over the scale.
        if (number)
            place.percent = {(wear->GetWidth() - number->GetWidth()) * 0.5f, -number->GetHeight()};
    }
    m_grids.push_back({.list = list, .usual = usual, .bench = bench});
}

// The light and the cover of a grid lie beside it in the menu: they keep their margins round it wherever it goes.
void CActorMenuOutfit::MoveAlong(CUIStatic* piece, const SPlace& from, const SPlace& to)
{
    if (!piece || piece->GetParent() != &m_menu)
        return;
    const Fvector2 grown{to.size.x - from.size.x, to.size.y - from.size.y};
    const Fvector2 at = piece->GetWndPos(), size = piece->GetWndSize();
    piece->SetWndPos({at.x + to.at.x - from.at.x, at.y + to.at.y - from.at.y});
    piece->SetWndSize({size.x + grown.x, size.y + grown.y});
    for (CUIWindow* const sign : piece->GetChildWndList())
    {
        const Fvector2 was = sign->GetWndPos();
        sign->SetWndPos({was.x + grown.x * 0.5f, was.y + grown.y * 0.5f});
    }
}

// The grids are empty then: things lie in the cells of one place only.
void CActorMenuOutfit::PlaceGrids(bool bench)
{
    if (m_at_bench == bench)
        return;
    m_at_bench = bench;
    for (const SGrid& grid : m_grids)
    {
        if (!grid.bench)
            continue;
        const SPlace& place = bench ? *grid.bench : grid.usual;
        const SPlace& left = bench ? grid.usual : *grid.bench;
        MoveAlong(grid.list->GetHighlighter(), left, place);
        MoveAlong(grid.list->GetBlocker(), left, place);
        grid.list->SetVerticalPlacement(place.upright);
        grid.list->SetCellSize(place.cell);
        grid.list->SetStartCellsCapacity(place.cells);
        if (grid.list->GetVirtualCells())
        {
            grid.list->SetWndPos(place.at);
            grid.list->SetWndSize(place.size);
            grid.list->SetMaxCellsCapacity(place.cells);
        }
        else
            grid.list->InitDragDropList(place.at, place.size); // with the scroll bar
        if (CUIProgressBar* const wear = grid.list->GetConditionIndicator())
        {
            wear->SetWndPos(place.wear);
            if (CUIStatic* const number = wear->Percent())
                number->SetWndPos(place.percent);
        }
    }
    if (!m_bench_tools)
        return;
    for (CUIInventoryToolbar* const tools : m_menu.m_inventory_tools)
    {
        if (tools->List() == m_menu.m_pLists[CUIActorMenu::eInventoryBagList])
            tools->Fold(bench ? m_bench_tools : std::nullopt);
    }
}

void CActorMenuOutfit::Bind(ui::Binder& shown)
{
    const ui::Inventory& inventory = ui::inventory();
    shown.Bind(inventory.belt_most, [this](u32) { ShowBelt(); });
    shown.Bind(inventory.belt_size, [this](u32) { ShowBelt(); });
    shown.Watch(inventory.belt, [this] { ShowBelt(); });
    shown.Watch(inventory.slots,
        [this]
        {
            ShowSlots();
            // the things of the places the layout has no grid for
            m_menu.ShowPane(EInventoryPane::Actor);
        });
    if (m_menu.m_pQuickSlot)
        shown.Watch(inventory.quick, [this] { m_menu.m_pQuickSlot->Show(ui::inventory().quick); });
}

void CActorMenuOutfit::ShowSlots()
{
    const auto& slots = ui::inventory().slots;
    CUIActorMenu::EachPlace([&](const CUIActorMenu::eActorMenuListType id) {
        CUIDragDropListEx* const list = m_menu.m_pLists[id];
        u16 slot;
        if (!list || !m_menu.SlotOfList(list, slot))
            return;
        const ui::SlotView* const there = slots.Find(slot);
        if (id == CUIActorMenu::eInventoryHelmetList || id == CUIActorMenu::eInventoryBackpackList)
            list->SetCellsCapacity(there && there->blocked ? Ivector2{0, 0} : list->MaxCellsCapacity());
        xr_vector<ui::ItemView> things;
        if (there && there->item.id != ui::ItemView::NoObject)
        {
            things.push_back(there->item);
            things.insert(things.end(), there->with.begin(), there->with.end());
        }
        list->SetGrouping(things.size() > 1);
        list->Show(things);
    });
}

void CActorMenuOutfit::ShowBelt()
{
    const ui::Inventory& inventory = ui::inventory();
    CUIDragDropListEx* const belt = m_menu.m_pLists[CUIActorMenu::eInventoryBeltList];
    if (!belt)
        return;
    belt->SetMaxCellsCapacity(belt->CalculateCapacity(int(inventory.belt_most.Get())));
    const int size = int(inventory.belt_size.Get());
    belt->SetCellsCapacity(size ? belt->CalculateCapacity(size) : Ivector2{0, 0});
    belt->Show(inventory.belt);
}

void CActorMenuOutfit::ShowFor(EMenuMode)
{
    const bool bench = m_menu.AtBench();
    PlaceGrids(bench);
    CUIActorMenu::EachPlace([&](const CUIActorMenu::eActorMenuListType id) {
        CUIDragDropListEx* const list = m_menu.m_pLists[id];
        const auto grid = std::ranges::find(m_grids, list, &SGrid::list);
        CUIActorMenu::ShowIfExist(list, !bench || (grid != m_grids.end() && grid->bench));
    });
    if (m_menu.m_pQuickSlot)
    {
        CUIWindow* const quick = m_menu.m_pQuickSlot;
        quick->Show(!bench);
        m_menu.m_pQuickSlot->UpdateLabels();
    }
    static_cast<CUIWindow*>(m_state)->Show(!bench);
}

void CActorMenuOutfit::RoomForEffects(const bool room) { m_state->RoomForEffects(room); }
