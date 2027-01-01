#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIActorMenu.h"

#include "xrInterface/Stage/UIHintStrip.h"
#include "xrInterface/Views/Inventory/BagWindowLook.h"
#include "xrInterface/Views/Inventory/UIActorMenuBag.h"
#include "xrInterface/Views/Inventory/UIActorMenuBargain.h"
#include "xrInterface/Views/Inventory/UIActorMenuOutfit.h"
#include "xrInterface/Views/Inventory/UIActorMenuSearch.h"
#include "xrInterface/Views/Inventory/UIContainerWnd.h"
#include "xrInterface/Views/Inventory/UIInventoryUpgradeWnd.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UIDragDropReferenceList.h"
#include "xrInterface/Views/Items/UIItemCompare.h"
#include "xrInterface/Views/Items/UIItemInfo.h"
#include "xrInterface/Views/Kit/UIHelper.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"
#include "xrInterface/Views/Talk/UIMessageBoxEx.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/PropertiesBox/UIPropertiesBox.h"
#include "xrUICore/ProgressBar/UIProgressBar.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/ui_focus.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
constexpr pcstr ACTOR_MENU_XML = "actor_menu.xml";
constexpr pcstr ACTOR_MENU_ITEM_XML = "actor_menu_item.xml";

CUIMessageBoxEx* make_message_box(pcstr node)
{
    auto* box = xr_new<CUIMessageBoxEx>();
    if (box->InitMessageBox(node))
        box->SetText("");
    else
        xr_delete(box);
    return box;
}
} // namespace

CUIActorMenu::CUIActorMenu() : CUIDialogWnd(CUIActorMenu::GetDebugType())
{
    // What is shown is asked of the model every frame.
    StayAwake(true);
    Construct();
}

CUIActorMenu::~CUIActorMenu()
{
    xr_delete(m_message_box_ok);
    xr_delete(m_UIPropertiesBox);

    xr_delete(m_hint_wnd);
    xr_delete(m_ItemInfo);

    ClearLists();
}

void CUIActorMenu::Construct()
{
    m_UIPropertiesBox = xr_new<CUIPropertiesBox>();
    m_UIPropertiesBox->InitPropertiesBox({0.f, 0.f}, g_bag_window_look->menu);
    m_UIPropertiesBox->SetWindowName("property_box");

    m_message_box_ok = make_message_box("message_box_ok");

    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, ACTOR_MENU_XML);

    CUIXmlInit::InitWindow(xml, "main", 0, this);
    m_hint_wnd = UIHelper::CreateHint(xml, "hint_wnd");
    m_LeftBackground = UIHelper::CreateStatic(xml, "left_background", this, false);
    m_frame = UIHelper::CreateNormalWindow(xml, "frame", this, false);
    m_other_frame = UIHelper::CreateNormalWindow(xml, "other_frame", this, false);
    m_bench_frame = UIHelper::CreateNormalWindow(xml, "workshop:frame", this, false);

    m_pUpgradeWnd = xr_new<CUIInventoryUpgradeWnd>();
    if (m_pUpgradeWnd->Init())
    {
        AttachChild(m_pUpgradeWnd);
        m_pUpgradeWnd->SetAutoDelete(true);
        m_pUpgradeWnd->Show(false);
    }
    else
    {
        Msg("! inventory_bench.xml did not load (missing or malformed): the technician has no bench");
        xr_delete(m_pUpgradeWnd);
    }

    // A later part lies over an earlier one.
    m_bargain = std::make_unique<CActorMenuBargain>(*this, xml);
    m_search = std::make_unique<CActorMenuSearch>(*this, xml);
    m_bag = std::make_unique<CActorMenuBag>(*this, xml);
    m_outfit = std::make_unique<CActorMenuOutfit>(*this, xml);
    m_pLists[eSearchLootActorBagList] = m_pLists[eInventoryBagList];
    if (CUIDragDropListEx* const trash = CreateList(xml, eTrashList, "dragdrop_trash", false))
        trash->m_f_drag_event = MakeDelegate<&CUIActorMenu::OnDragItemOnTrash>(this);
    InitTrashSign(xml);

    m_exit_button = UIHelper::Create3tButton(xml, "exit_button", this, false);
    RegisterCallback(m_exit_button, BUTTON_CLICKED, MakeDelegate<&CUIActorMenu::OnBtnExitClicked>(this));
    // The gamepad and the keyboard have their own ways out.
    if (m_exit_button)
        UI().Focus().UnregisterFocusable(m_exit_button);
    InitHintStrip(xml);
    if (const CUIHintStrip* const strip = HintStrip(); strip && xml.NavigateToNode("hint_strip_wide", 0))
    {
        m_strip_narrow = strip->GetWndRect();
        const auto number = [&](pcstr attribute) { return xml.ReadAttribFlt("hint_strip_wide", 0, attribute); };
        m_strip_wide.set(number("x"), number("y"), number("x") + number("width"), number("y") + number("height"));
    }

    m_ItemInfo = xr_new<CUIItemInfo>();
    m_ItemInfo->InitItemInfo(ACTOR_MENU_ITEM_XML);
    m_ItemInfo->Hide();
    InitInfoPlaces(xml);

    InitInventoryTools();
    if (m_bench_frame)
        m_outfit->ReadBench(xml);
    InitHotkeys(xml);
    InitSounds(xml);
    InitInput();

    AttachChild(m_UIPropertiesBox);
    m_UIPropertiesBox->Hide();
    RegisterCallback(
        m_UIPropertiesBox, PROPERTY_CLICKED, MakeDelegate<&CUIActorMenu::ProcessPropertiesBoxClicked>(this));

    m_bag->Bind(m_shown);
    m_outfit->Bind(m_shown);
    m_bargain->Bind(m_shown);
    m_search->Bind(m_shown);
    m_shown.Watch(ui::inventory().deeds, [this] { PlayDeeds(); });
    ShowParts();
}

void CUIActorMenu::InitTrashSign(CUIXml& xml)
{
    m_trash_sign = std::make_unique<CUIStatic>("Trash icon");
    if (xml.NavigateToNode("trash_sign", 0))
    {
        CUIXmlInit::InitStatic(xml, "trash_sign", 0, m_trash_sign.get());
        return;
    }
    m_trash_sign->SetWndSize({g_bag_window_look->trash_sign.x * UI().get_current_kx(), g_bag_window_look->trash_sign.y});
    m_trash_sign->SetStretchTexture(true);
    m_trash_sign->InitTexture(g_bag_window_look->trash_picture.c_str());
}

void CUIActorMenu::InitInfoPlaces(CUIXml& xml)
{
    m_info_back = UIHelper::CreateStatic(xml, "info_back", this, false);
    if (m_info_back)
        m_info_back->Show(false);

    const XML_NODE root = xml.GetLocalRoot();
    xml.SetLocalRoot(xml.NavigateToNode("info_places", 0));
    const XML_NODE places = xml.GetLocalRoot();
    constexpr std::pair<EMenuMode, pcstr> nodes[] = {
        {mmInventory, "inventory"}, {mmTrade, "trade"}, {mmUpgrade, "upgrade"}, {mmDeadBodySearch, "search"}};
    for (const auto& [mode, node] : nodes)
    {
        if (!places || !xml.NavigateToNode(node, 0))
            continue;
        SInfoPlace& place = m_info_places[mode];
        const auto number = [&](pcstr attribute) { return xml.ReadAttribFlt(node, 0, attribute); };
        place.room.set(number("x"), number("y"), number("x") + number("width"), number("y") + number("height"));
        xml.SetLocalRoot(xml.NavigateToNode(node, 0));
        for (size_t i = 0, count = size_t(xml.GetNodesNum(xml.GetLocalRoot(), "top")); i != count; ++i)
            place.tops.push_back(xml.ReadAttribFlt("top", i, "y"));
        xml.SetLocalRoot(places);
        if (place.tops.empty())
            place.tops.push_back(place.room.lt.y);
        std::ranges::sort(place.tops);
    }
    xml.SetLocalRoot(root);
}

void CUIActorMenu::InitSounds(CUIXml& xml)
{
    const XML_NODE root = xml.GetLocalRoot();
    xml.SetLocalRoot(xml.NavigateToNode("action_sounds", 0));
    constexpr std::pair<eActorMenuSndAction, pcstr> nodes[] = {{eSndOpen, "snd_open"}, {eSndClose, "snd_close"},
        {eItemToSlot, "snd_item_to_slot"}, {eItemToBelt, "snd_item_to_belt"}, {eItemToRuck, "snd_item_to_ruck"},
        {eProperties, "snd_properties"}, {eDropItem, "snd_drop_item"}, {eAttachAddon, "snd_attach_addon"},
        {eDetachAddon, "snd_detach_addon"}, {eItemUse, "snd_item_use"}};
    static_assert(std::size(nodes) == eSndMax);
    for (const auto& [action, node] : nodes)
        sounds[action].create(xml.Read(node, 0, nullptr), st_Effect, sg_SourceType);
    xml.SetLocalRoot(root);
}

CUIDragDropListEx* CUIActorMenu::CreateList(
    CUIXml& xml, eActorMenuListType id, pcstr node, bool required, pcstr wear, pcstr light, pcstr cover)
{
    CUIDragDropListEx* const list = UIHelper::CreateDragDropListEx(xml, node, this, required);
    m_pLists[id] = list;
    if (!list)
        return nullptr;

    const auto spacing = [&](pcstr of)
    { return Fvector2{xml.ReadAttribFlt(of, 0, "dx", 0.0f), xml.ReadAttribFlt(of, 0, "dy", 0.0f)}; };
    if (wear)
        list->SetConditionIndicator(UIHelper::CreateProgressBar(xml, wear, this, false));
    if (light)
        list->SetHighlighter(UIHelper::CreateStatic(xml, light, this, false), spacing(light));
    if (cover)
        list->SetBlocker(UIHelper::CreateStatic(xml, cover, this, false), spacing(cover));
    BindDragDropListEvents(list, m_gates[id]);
    return list;
}

void CUIActorMenu::BindDragDropListEvents(CUIDragDropListEx* list, SGate& gate)
{
    gate = {this, list};
    list->m_f_may_take = MakeDelegate<&SGate::MayTake>(&gate);
    list->m_f_item_drop = MakeDelegate<&CUIActorMenu::OnItemDrop>(this);
    list->m_f_item_start_drag = MakeDelegate<&CUIActorMenu::OnItemStartDrag>(this);
    list->m_f_item_db_click = MakeDelegate<&CUIActorMenu::OnItemDbClick>(this);
    list->m_f_item_selected = MakeDelegate<&CUIActorMenu::OnItemSelected>(this);
    list->m_f_item_rbutton_click = MakeDelegate<&CUIActorMenu::OnItemRButtonClick>(this);
    list->m_f_item_focus_received = MakeDelegate<&CUIActorMenu::OnItemFocusReceive>(this);
    list->m_f_item_focus_lost = MakeDelegate<&CUIActorMenu::OnItemFocusLost>(this);
    list->m_f_item_focused_update = MakeDelegate<&CUIActorMenu::OnItemFocusedUpdate>(this);
}

void CUIActorMenu::RegisterCallback(CUIWindow* window, s16 event, const CUIWndCallback::void_function& callback)
{
    if (!window)
        return;
    Register(window);
    AddCallback(window, event, callback);
}

bool CUIActorMenu::ShowIfExist(CUIWindow* window, bool status)
{
    if (window)
        window->Show(status);
    return window != nullptr;
}
