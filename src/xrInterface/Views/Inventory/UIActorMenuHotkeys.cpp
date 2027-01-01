// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Views/Inventory/UIActorMenuHotkeys.h"

#include "xrInterface/Model/Inventory.h"
#include "xrInterface/Model/InventoryTools.h"
#include "xrInterface/Stage/PadStage.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrInterface/Views/Inventory/UIActorMenuOutfit.h"
#include "xrInterface/Views/Inventory/UIActorMenuTools.h"
#include "xrInterface/Views/Inventory/UIContainerWnd.h"
#include "xrInterface/Views/Items/UICellItem.h"
#include "xrInterface/Views/Items/UIDragDropListEx.h"
#include "xrInterface/Views/Items/UIItemCompare.h"
#include "xrInterface/Views/Kit/UIXmlInit.h"

#include "xrCore/Text/PathParts.h"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_input.h"
#include "xrUICore/Buttons/UI3tButton.h"
#include "xrUICore/Cursor/UICursor.h"
#include "xrUICore/PropertiesBox/UIPropertiesBox.h"
#include "xrUICore/ScrollView/UIScrollView.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
struct BagKeysLook
{
    float row_height, chip_inside, chip_least, keys_width, chip_gap, chip_padding, plus_width;
    float cross, cross_line, words_right, words_least, words_under, rule, hover_still;
    shared_str cross_color;
    void Read(const Tuning::Section& in)
    {
        in(row_height, "row_height");
        in(chip_inside, "chip_inside");
        in(chip_least, "chip_least");
        in(keys_width, "keys_width");
        in(chip_gap, "chip_gap");
        in(chip_padding, "chip_padding");
        in(plus_width, "plus_width");
        in(cross, "cross");
        in(cross_line, "cross_line");
        in(cross_color, "cross_color");
        in(words_right, "words_right");
        in(words_least, "words_least");
        in(words_under, "words_under");
        in(rule, "rule");
        in(hover_still, "hover_still");
    }
};
const Tuning::Table<BagKeysLook> g_bag_keys_look{"engine_bag_keys"};

constexpr pcstr hotkeys_xml = "inventory_hotkeys.xml";
constexpr pcstr panel_xml = "actor_menu_hotkeys.xml";
constexpr pcstr panel_node = "hotkeys_panel";

xr_vector<SInventoryHotkey> g_hotkeys;
bool g_loaded{};
u8 g_fake_modifiers{};
int g_fake_key{};

void parse_modifiers(pcstr text, SInventoryHotkey& hotkey)
{
    hotkey.modifiers = 0;
    hotkey.hold_key = 0;
    string128 part;
    for (int i = 0, n = _GetItemCount(text, '+'); i < n; ++i)
    {
        _GetItem(text, i, part, '+');
        _Trim(part);
        if (0 == xr_stricmp(part, "alt"))
            hotkey.modifiers |= SInventoryHotkey::Alt;
        else if (0 == xr_stricmp(part, "ctrl"))
            hotkey.modifiers |= SInventoryHotkey::Ctrl;
        else if (0 == xr_stricmp(part, "shift"))
            hotkey.modifiers |= SInventoryHotkey::Shift;
        else if (const int key = inventory_hotkeys::key_of(part); key > 0)
            hotkey.hold_key = key;
        else if (part[0])
            Msg("! [ui] inventory hotkey [%s]: unknown key [%s]", hotkey.id.c_str(), part);
    }
}

void parse_trigger(pcstr text, SInventoryHotkey& hotkey)
{
    constexpr std::pair<pcstr, EHotkeyTrigger> names[] = {{"hover", EHotkeyTrigger::Hover},
        {"lmb", EHotkeyTrigger::LeftClick}, {"rmb", EHotkeyTrigger::RightClick}, {"mmb", EHotkeyTrigger::MiddleClick},
        {"wheel_up", EHotkeyTrigger::WheelUp}, {"wheel_down", EHotkeyTrigger::WheelDown},
        {"hold", EHotkeyTrigger::Hold}, {"none", EHotkeyTrigger::None}};
    for (const auto& [name, trigger] : names)
    {
        if (0 == xr_stricmp(text, name))
        {
            hotkey.trigger = trigger;
            return;
        }
    }
    // key:<the key's bind name or letter>
    if (0 == strncmp(text, "key:", 4))
    {
        if (const int dik = inventory_hotkeys::key_of(text + 4); dik > 0)
        {
            hotkey.trigger = EHotkeyTrigger::Key;
            hotkey.key = dik;
            return;
        }
    }
    Msg("! [ui] inventory hotkey [%s]: unknown trigger [%s]", hotkey.id.c_str(), text);
    hotkey.trigger = EHotkeyTrigger::None;
}

u8 parse_windows(pcstr text)
{
    u8 result{};
    string128 part;
    for (int i = 0, n = _GetItemCount(text); i < n; ++i)
    {
        _GetItem(text, i, part);
        _Trim(part);
        if (0 == xr_stricmp(part, "inventory"))
            result |= SInventoryHotkey::Inventory;
        else if (0 == xr_stricmp(part, "trade"))
            result |= SInventoryHotkey::Trade;
        else if (0 == xr_stricmp(part, "loot"))
            result |= SInventoryHotkey::Loot;
        else if (0 == xr_stricmp(part, "upgrade"))
            result |= SInventoryHotkey::Upgrade;
        else if (0 == xr_stricmp(part, "all"))
            result |= SInventoryHotkey::Every;
    }
    return result;
}

void read_file(CUIXml& xml)
{
    for (int i = 0, count = xml.GetNodesNum(xml.GetRoot(), "hotkey"); i < count; ++i)
    {
        const shared_str id = xml.ReadAttrib("hotkey", i, "id", "");
        if (!id.size())
            continue;
        const auto it = std::ranges::find(g_hotkeys, id, &SInventoryHotkey::id);
        if (xml.ReadAttribInt("hotkey", i, "remove", 0))
        {
            if (it != g_hotkeys.end())
                g_hotkeys.erase(it);
            continue;
        }

        // An id read before is changed by what this node sets; a new one starts after the last.
        SInventoryHotkey hotkey;
        if (it != g_hotkeys.end())
            hotkey = *it;
        else
            hotkey.order = g_hotkeys.empty() ? 10.0f : g_hotkeys.back().order + 10.0f;
        hotkey.id = id;
        if (cpcstr keys = xml.ReadAttrib("hotkey", i, "keys", nullptr))
            parse_modifiers(keys, hotkey);
        if (cpcstr trigger = xml.ReadAttrib("hotkey", i, "trigger", nullptr))
            parse_trigger(trigger, hotkey);
        if (cpcstr action = xml.ReadAttrib("hotkey", i, "action", nullptr))
            hotkey.action = action;
        if (cpcstr caption = xml.ReadAttrib("hotkey", i, "caption", nullptr))
            hotkey.caption = caption;
        constexpr pcstr window_captions[] = { "caption_inventory", "caption_trade", "caption_loot", "caption_upgrade" };
        for (u8 w = 0; w < std::size(window_captions); ++w)
        {
            if (cpcstr caption = xml.ReadAttrib("hotkey", i, window_captions[w], nullptr))
                hotkey.window_caption[w] = caption;
        }
        if (cpcstr group = xml.ReadAttrib("hotkey", i, "group", nullptr))
            hotkey.group = group;
        if (cpcstr windows = xml.ReadAttrib("hotkey", i, "windows", nullptr))
            hotkey.windows = parse_windows(windows);
        if (cpcstr label = xml.ReadAttrib("hotkey", i, "label", nullptr))
        {
            hotkey.label.clear();
            string256 part;
            for (int k = 0, n = _GetItemCount(label, '|'); k < n; ++k)
                hotkey.label.emplace_back(_Trim(_GetItem(label, k, part, '|')));
        }
        hotkey.order = xml.ReadAttribFlt("hotkey", i, "order", hotkey.order);

        if (it != g_hotkeys.end())
            *it = hotkey;
        else
            g_hotkeys.push_back(hotkey);
    }
}

void load()
{
    g_loaded = true;
    g_hotkeys.clear();

    CUIXml xml;
    if (xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, hotkeys_xml, false))
        read_file(xml);

    // A mod's inventory_hotkeys_<name>.xml, in name order.
    FS_FileSet files;
    string_path mask;
    strconcat(mask, UI_PATH, DELIMITER "inventory_hotkeys_*.xml");
    FS.file_list(files, "$game_config$", FS_ListFiles, mask);
    for (const auto& file : files)
    {
        const PathParts path(file.name);
        // a widescreen twin is loaded in place of its file, never on its own
        if (path.name.size() > 3 && path.name.ends_with("_16"))
            continue;
        const pcstr name = file.name.c_str() + path.folder.size();
        CUIXml mod;
        if (mod.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, name, false))
            read_file(mod);
    }

    std::stable_sort(g_hotkeys.begin(), g_hotkeys.end(),
        [](const SInventoryHotkey& a, const SInventoryHotkey& b) { return a.order < b.order; });
}

xr_string key_words(int dik)
{
    const keyboard_key* key = DikToPtr(dik, true);
    if (!key)
        return "?";
    const pcstr name = KeyLocalName(*key);
    return *name ? name : key->key_name;
}

bool held(SDL_Scancode left, SDL_Scancode right)
{
    return pInput->iGetAsyncKeyState(left) || pInput->iGetAsyncKeyState(right);
}

bool key_held(int key) { return key > 0 && (key == g_fake_key || pInput->iGetAsyncKeyState(key)); }

// the modifiers exactly, and the held key when the hotkey has one
bool modifiers_held(const SInventoryHotkey& hotkey, u8 modifiers)
{
    return hotkey.modifiers == modifiers && (!hotkey.hold_key || key_held(hotkey.hold_key));
}
} // namespace

const xr_vector<SInventoryHotkey>& inventory_hotkeys::all()
{
    if (!g_loaded)
        load();
    return g_hotkeys;
}

void inventory_hotkeys::reset() { g_loaded = false; }

bool SInventoryHotkey::OfPad() const { return CPadStage::IsButton(key); }

u8 inventory_hotkeys::held_modifiers()
{
    u8 result = g_fake_modifiers;
    if (held(SDL_SCANCODE_LALT, SDL_SCANCODE_RALT))
        result |= SInventoryHotkey::Alt;
    if (held(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL))
        result |= SInventoryHotkey::Ctrl;
    if (held(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT))
        result |= SInventoryHotkey::Shift;
    return result;
}

const SInventoryHotkey* inventory_hotkeys::find(EHotkeyTrigger trigger, u8 window, int key)
{
    const u8 modifiers = held_modifiers();
    const SInventoryHotkey* plain = nullptr;
    for (const SInventoryHotkey& hotkey : all())
    {
        if (hotkey.trigger != trigger || !(hotkey.windows & window) || !hotkey.action.size() ||
            (trigger == EHotkeyTrigger::Key && hotkey.key != key) || !modifiers_held(hotkey, modifiers))
        {
            continue;
        }
        if (hotkey.hold_key)
            return &hotkey;
        if (!plain)
            plain = &hotkey;
    }
    return plain;
}

bool inventory_hotkeys::holding(pcstr action, u8 window)
{
    const SInventoryHotkey* hotkey = find(EHotkeyTrigger::Hold, window);
    return hotkey && hotkey->action == action;
}

int inventory_hotkeys::key_of(pcstr name)
{
    if (!name || !name[0])
        return 0;
    if (const int dik = KeynameToDik(name, true); dik > 0)
        return dik;
    // a letter or a word of a key: C, F1, RETURN
    string64 bind;
    xr_sprintf(bind, "k%s", name);
    for (char* c = bind + 1; *c; ++c)
        *c = char(toupper(u8(*c)));
    const int dik = KeynameToDik(bind, true);
    return dik > 0 ? dik : 0;
}

xr_vector<xr_string> inventory_hotkeys::keys(const SInventoryHotkey& hotkey)
{
    xr_vector<xr_string> result;
    const auto words = [&result](pcstr id) { result.emplace_back(StringTable().translate(id).c_str()); };

    for (const shared_str& part : hotkey.label)
    {
        if (0 != strncmp(part.c_str(), "action:", 7))
        {
            words(part.c_str());
            continue;
        }
        const EGameActions action = ActionNameToId(part.c_str() + 7, true);
        cpcstr bound = action != kNOTBINDED ? GetActionBinding(action) : nullptr;
        result.emplace_back(bound && bound[0] ? bound : "-");
    }
    if (!hotkey.label.empty())
        return result;

    if (hotkey.modifiers & SInventoryHotkey::Ctrl)
        words("st_da_hk_ctrl");
    if (hotkey.modifiers & SInventoryHotkey::Alt)
        words("st_da_hk_alt");
    if (hotkey.modifiers & SInventoryHotkey::Shift)
        words("st_da_hk_shift");
    if (hotkey.hold_key)
        result.push_back(key_words(hotkey.hold_key));

    constexpr pcstr triggers[] = {"", "st_da_hk_hover", "st_da_hk_lmb", "st_da_hk_rmb", "st_da_hk_mmb",
        "st_da_hk_wheel_up", "st_da_hk_wheel_down", "", "st_da_hk_hold"};
    static_assert(std::size(triggers) == size_t(EHotkeyTrigger::Hold) + 1);
    if (hotkey.trigger == EHotkeyTrigger::Key)
        result.push_back(key_words(hotkey.key));
    else if (triggers[u8(hotkey.trigger)][0])
        words(triggers[u8(hotkey.trigger)]);
    return result;
}

xr_string inventory_hotkeys::keys_of_action(const shared_str& action)
{
    const auto it = std::ranges::find_if(all(), [&](const SInventoryHotkey& hotkey)
        { return hotkey.action == action && hotkey.trigger == EHotkeyTrigger::Key && !hotkey.OfPad(); });
    xr_string result;
    if (it == all().end())
        return result;
    for (const xr_string& key : keys(*it))
        result.append(result.empty() ? "" : " + ").append(key);
    return result;
}

int inventory_hotkeys::pad_button_of_action(const shared_str& action)
{
    const auto it = std::ranges::find_if(all(), [&](const SInventoryHotkey& hotkey)
        { return hotkey.action == action && hotkey.trigger == EHotkeyTrigger::Key && hotkey.OfPad(); });
    return it != all().end() ? it->key : 0;
}

void inventory_hotkeys::set_fake_held(u8 modifiers, int key)
{
    g_fake_modifiers = modifiers;
    g_fake_key = key;
}

// =================================================================================================

bool CUIInventoryHotkeysPanel::Init(CUIXml& actor_menu_xml)
{
    // The actor_menu layout may place the panel itself; for one that does not, there is a layout of its own.
    if (actor_menu_xml.NavigateToNode(panel_node, 0))
        return InitFrom(actor_menu_xml);
    CUIXml own;
    return own.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, panel_xml, false) && own.NavigateToNode(panel_node, 0) &&
        InitFrom(own);
}

bool CUIInventoryHotkeysPanel::InitFrom(CUIXml& xml)
{
    // The pieces of steel round the panel lie under all else in it.
    string128 path;
    const auto node = [&path](pcstr child) -> pcstr { return strconcat(path, panel_node, ":", child); };
    constexpr pcstr places[] = {"place_inventory", "place_trade", "place_loot", "place_upgrade"};
    static_assert(std::size(places) == std::tuple_size_v<decltype(m_places)>);
    for (size_t i = 0; i < std::size(places); ++i)
    {
        if (!xml.NavigateToNode(node(places[i]), 0))
            continue;
        auto* steel = xr_new<CUIWindow>(places[i]);
        steel->SetAutoDelete(true);
        AttachChild(steel);
        CUIXmlInit::InitWindow(xml, path, 0, steel);
        m_places[i] = {steel, steel->GetWndRect()};
        steel->SetWndPos({});
        steel->Show(false);
    }

    CUIXmlInit::InitWindow(xml, panel_node, 0, this);
    m_place = GetWndRect();
    const auto number = [&](pcstr name, float usual) { return xml.ReadAttribFlt(panel_node, 0, name, usual); };
    const BagKeysLook& tuned = *g_bag_keys_look;
    m_row_height = number("row_height", tuned.row_height);
    m_chip_height = number("chip_height", std::max(m_row_height - tuned.chip_inside, tuned.chip_least));
    m_keys_width = number("keys_width", tuned.keys_width);
    m_chip_gap = number("chip_gap", tuned.chip_gap);
    m_chip_padding = number("chip_padding", tuned.chip_padding);
    m_plus_width = number("plus_width", tuned.plus_width);
    m_slash_width = number("slash_width", m_plus_width);
    m_group_gap = number("group_gap", 0.f);

    if (xml.NavigateToNode(node("title"), 0))
    {
        auto* title = xr_new<CUIStatic>("title");
        title->SetAutoDelete(true);
        AttachChild(title);
        CUIXmlInit::InitStatic(xml, path, 0, title);
    }

    m_list = xr_new<CUIScrollView>();
    m_list->SetAutoDelete(true);
    AttachChild(m_list);
    CUIXmlInit::InitScrollView(xml, node("list"), 0, m_list);
    m_list_size = m_list->GetWndSize();

    if (xml.NavigateToNode(node("close"), 0))
        InitClose(xml, path);

    m_chip_skin = UIShape::ReadSkin(xml, node("chip"), 0);
    m_rule_skin = UIShape::ReadSkin(xml, node("rule"), 0);
    const auto words = [&](pcstr child, SWords& look)
    {
        if (xml.NavigateToNode(node(child), 0))
            CUIXmlInit::InitFont(xml, path, 0, look.color, look.font);
    };
    words("chip:text", m_chip_words);
    words("plus:text", m_plus_words);
    words("caption:text", m_caption_words);

    Show(false);
    return true;
}

void CUIInventoryHotkeysPanel::InitClose(CUIXml& xml, pcstr path)
{
    m_close = xr_new<CUI3tButton>();
    m_close->SetAutoDelete(true);
    AttachChild(m_close);
    CUIXmlInit::Init3tButton(xml, path, 0, m_close);

    // the cross in the button, in its caption's colour
    auto* cross = xr_new<CUIStatic>("cross");
    cross->SetAutoDelete(true);
    m_close->AttachChild(cross);
    const Fvector2 size = m_close->GetWndSize();
    const float side = size.y * g_bag_keys_look->cross;
    const float kx = UI().get_current_kx();
    cross->SetWndPos({(size.x - side * kx) * 0.5f, (size.y - side) * 0.5f});
    cross->SetWndSize({side * kx, side});
    auto skin = std::make_unique<SUIShapeSkin>();
    SUIShapeStyle& look = skin->looks[SUIShapeSkin::Normal];
    look.kind = SUIShapeStyle::Kind::Cross;
    look.fill = UIShape::ParseColor(xml.ReadAttrib(path, 0, "cross", g_bag_keys_look->cross_color.c_str()), 0xFFFFFFFF);
    look.border = g_bag_keys_look->cross_line;
    cross->SetShapeSkin(std::move(skin));
    cross->Enable(false);
}

bool CUIInventoryHotkeysPanel::IsUnderCursor() const
{
    if (!IsShown())
        return false;
    Frect rect;
    GetAbsoluteRect(rect);
    const Fvector2 cursor = GetUICursor().GetCursorPosition();
    return rect.in(cursor.x, cursor.y);
}

bool CUIInventoryHotkeysPanel::OnMouseAction(float x, float y, EUIMessages mouse_action)
{
    inherited::OnMouseAction(x, y, mouse_action);
    // nothing under the panel takes a click or the wheel while the cursor is over it
    return true;
}

bool CUIInventoryHotkeysPanel::ScrollAt(const Fvector2& at, const float by)
{
    inherited::ScrollAt(at, by);
    return true;
}

void CUIInventoryHotkeysPanel::Place(u8 window)
{
    Frect place = m_place;
    for (size_t i = 0; i < m_places.size(); ++i)
    {
        const SPlace& own = m_places[i];
        if (!own.steel)
            continue;
        const bool here = window & (1 << i);
        own.steel->Show(here);
        if (here)
            place = own.rect;
    }
    SetWndRect(place);
    m_list->SetWndSize(
        {m_list_size.x + place.width() - m_place.width(), m_list_size.y + place.height() - m_place.height()});
}

CUIStatic* CUIInventoryHotkeysPanel::MakeWords(
    CUIWindow* row, pcstr name, pcstr text, const SWords& look, const Fvector2& pos, const Fvector2& size)
{
    auto* words = xr_new<CUIStatic>(name);
    words->SetAutoDelete(true);
    row->AttachChild(words);
    if (look.font)
        words->TextItemControl()->SetFont(look.font);
    words->TextItemControl()->SetTextColor(look.color);
    words->TextItemControl()->SetVTextAlignment(valCenter);
    words->SetWndPos(pos);
    words->SetWndSize(size);
    words->SetText(text);
    return words;
}

float CUIInventoryHotkeysPanel::MakeKeys(CUIWindow* row, const xr_vector<xr_string>& keys, float x, float y)
{
    const float kx = UI().get_current_kx();
    for (size_t i = 0; i < keys.size(); ++i)
    {
        if (i)
            x += MakeSign(row, "+", m_plus_width, x, y);
        CUIStatic* chip = MakeWords(row, "chip", keys[i].c_str(), m_chip_words,
            {x, y + (m_row_height - m_chip_height) * 0.5f}, {m_chip_height * kx, m_chip_height});
        chip->TextItemControl()->SetTextAlignment(CGameFont::alCenter);
        chip->AdjustWidthToText();
        chip->SetWidth(std::max(chip->GetWidth() + 2.f * m_chip_padding * kx, m_chip_height * kx));
        if (m_chip_skin)
            chip->SetShapeSkin(std::make_unique<SUIShapeSkin>(*m_chip_skin));
        x += chip->GetWidth();
    }
    return x;
}

float CUIInventoryHotkeysPanel::MakeSign(CUIWindow* row, pcstr sign, float width, float x, float y)
{
    const float taken = (width + m_chip_gap) * UI().get_current_kx();
    CUIStatic* words = MakeWords(row, "sign", sign, m_plus_words, {x, y}, {taken, m_row_height});
    words->TextItemControl()->SetTextAlignment(CGameFont::alCenter);
    return taken;
}

void CUIInventoryHotkeysPanel::Fill(u8 window)
{
    Place(window);
    m_list->Clear();

    // Two ways to do one thing are one line.
    struct SLine
    {
        const SInventoryHotkey* first;
        xr_vector<xr_vector<xr_string>> ways;
    };
    xr_vector<SLine> lines;
    for (const SInventoryHotkey& hotkey : inventory_hotkeys::all())
    {
        if (!(hotkey.windows & window) || hotkey.OfPad())
            continue;
        const auto same = std::ranges::find_if(lines, [&](const SLine& line)
            {
                return hotkey.action.size() && line.first->action == hotkey.action &&
                    line.first->Caption(window) == hotkey.Caption(window);
            });
        if (same != lines.end())
            same->ways.push_back(inventory_hotkeys::keys(hotkey));
        else
            lines.push_back({&hotkey, {inventory_hotkeys::keys(hotkey)}});
    }

    const float kx = UI().get_current_kx();
    const BagKeysLook& tuned = *g_bag_keys_look;
    const float width = m_list->GetDesiredChildWidth();
    shared_str group;
    for (bool first = true; const SLine& line : lines)
    {
        // A line of no group belongs to the one above it.
        const shared_str& own = line.first->group;
        const float top = !first && own.size() && own != group ? m_group_gap : 0.f;
        if (own.size())
            group = own;
        first = false;

        auto* row = xr_new<CUIWindow>("hotkey");
        row->SetWndSize({width, m_row_height});
        float x = 0.f;
        for (size_t i = 0; i < line.ways.size(); ++i)
        {
            if (i)
                x += MakeSign(row, "/", m_slash_width, x, top);
            x = MakeKeys(row, line.ways[i], x, top);
        }

        // What it does, in the rest of the line, as many lines of text as it takes.
        const float from = std::max(m_keys_width * kx, x + 2.f * m_chip_padding * kx);
        CUIStatic* caption = MakeWords(row, "caption", StringTable().translate(line.first->Caption(window)).c_str(),
            m_caption_words, {from, top}, {std::max(width - from - tuned.words_right * kx, tuned.words_least), m_row_height});
        caption->SetTextComplexMode(true);
        caption->AdjustHeightToText();
        const float height = std::max(m_row_height, caption->GetHeight() + tuned.words_under);
        caption->SetHeight(height);
        row->SetHeight(top + height);

        if (m_rule_skin)
        {
            CUIStatic* rule = MakeWords(row, "rule", "", m_caption_words, {0.f, top + height - tuned.rule}, {width, tuned.rule});
            rule->SetShapeSkin(std::make_unique<SUIShapeSkin>(*m_rule_skin));
        }
        m_list->AddWindow(row, true);
    }
}

// =================================================================================================
// The actor menu's side: what a hotkey does in the window it is pressed in, and the picks of a comparison

namespace
{
pcstr window_name(u8 window)
{
    switch (window)
    {
    case SInventoryHotkey::Trade: return "trade";
    case SInventoryHotkey::Loot: return "loot";
    case SInventoryHotkey::Upgrade: return "upgrade";
    default: return "inventory";
    }
}

bool shown_on_screen(const CUIWindow* w)
{
    for (; w; w = w->GetParent())
    {
        if (!w->IsShown())
            return false;
    }
    return true;
}

// The numbers of all that lies in a cell, in the order they leave it: the one on top, whose cell it is, goes last.
xr_vector<u16> pile_of(CUICellItem* cell)
{
    xr_vector<u16> pile;
    for (u32 i = cell->ChildsCount(); i > 0; --i)
        pile.push_back(cell->Child(i - 1)->id());
    pile.push_back(cell->id());
    return pile;
}

bool on_the_player(EDDListType list) { return list == iActorSlot || list == iActorBag || list == iActorBelt; }
} // namespace

void CUIActorMenu::InitHotkeys(CUIXml& uiXml)
{
    // the picks of a comparison, over the icons of every grid
    for (CUIDragDropListEx* list : m_pLists)
    {
        if (list)
            list->SetCellState(MakeDelegate<&CUIActorMenu::CellPickState>(this));
    }
    ShowPicks();
    AddInput({.action = kUI_CLICK_1, .words = "st_da_hk_compare",
        .act = [this](int)
        {
            if (CUICellItem* cell = CellUnderCursor())
                TogglePick(cell);
        },
        .can = [this] { return !GridsCovered(); }});

    m_hotkeys_panel = xr_new<CUIInventoryHotkeysPanel>();
    if (m_hotkeys_panel->Init(uiXml))
    {
        m_hotkeys_panel->SetAutoDelete(true);
        AttachChild(m_hotkeys_panel);
        if (m_hotkeys_panel->CloseButton())
        {
            RegisterCallback(
                m_hotkeys_panel->CloseButton(), BUTTON_CLICKED, MakeDelegate<&CUIActorMenu::OnHotkeysPanelClose>(this));
        }
    }
    else
        xr_delete(m_hotkeys_panel);

    m_compare_wnd = std::make_unique<CUIItemCompare>();
    if (!m_compare_wnd->Init(uiXml))
        m_compare_wnd.reset();
    m_container_wnd = std::make_unique<CUIContainerWnd>();
    if (!m_container_wnd->Init())
        m_container_wnd.reset();
}

u8 CUIActorMenu::HotkeyWindow() const
{
    switch (m_currMenuMode)
    {
    case mmTrade: return SInventoryHotkey::Trade;
    case mmDeadBodySearch: return SInventoryHotkey::Loot;
    case mmUpgrade: return SInventoryHotkey::Upgrade;
    case mmInventory: return SInventoryHotkey::Inventory;
    default: return 0;
    }
}

void CUIActorMenu::SyncHotkeys()
{
    if (m_compare_wnd && m_compare_wnd->IsShown() && m_currMenuMode == mmUndefined)
        m_compare_wnd->Close();
    if (m_container_wnd && m_container_wnd->IsShown() && m_currMenuMode == mmUndefined)
        m_container_wnd->HideDialog();
    const bool show = m_hotkeys_panel && g_inventory_hotkeys_panel && m_currMenuMode != mmUndefined;
    m_outfit->RoomForEffects(m_currMenuMode == mmInventory && !show);
    if (!m_hotkeys_panel)
        return;
    if (show)
        m_hotkeys_panel->Fill(HotkeyWindow());
    m_hotkeys_panel->Show(show);
    for (CUIInventoryToolbar* toolbar : m_inventory_tools)
        toolbar->CheckAction("toggle_panel", show);
}

void CUIActorMenu::ShowHotkeysPanel(bool show)
{
    g_inventory_hotkeys_panel = show;
    SyncHotkeys();
}

bool CUIActorMenu::HotkeysPanelShown() const { return m_hotkeys_panel && m_hotkeys_panel->IsShown(); }

void CUIActorMenu::OnHotkeysPanelClose(CUIWindow*, void*) { ShowHotkeysPanel(false); }

bool CUIActorMenu::OverHotkeysPanel() const { return m_hotkeys_panel && m_hotkeys_panel->IsUnderCursor(); }

CUICellItem* CUIActorMenu::CellUnderCursor()
{
    const Fvector2 cursor = GetUICursor().GetCursorPosition();
    for (CUIDragDropListEx* list : m_pLists)
    {
        if (!list || !shown_on_screen(list))
            continue;
        Frect area;
        list->GetAbsoluteRect(area);
        if (!area.in(cursor.x, cursor.y))
            continue;
        for (CUIWindow* w : list->GetContainer()->GetChildWndList())
        {
            if (!w->IsShown())
                continue;
            Frect rect;
            w->GetAbsoluteRect(rect);
            if (rect.in(cursor.x, cursor.y))
                return static_cast<CUICellItem*>(w);
        }
    }
    return nullptr;
}

bool CUIActorMenu::FindCellCenter(pcstr section, Fvector2& at)
{
    for (CUIDragDropListEx* list : m_pLists)
    {
        if (!list || !shown_on_screen(list))
            continue;
        for (CUIWindow* w : list->GetContainer()->GetChildWndList())
        {
            const CUICellItem* cell = static_cast<CUICellItem*>(w);
            if (!cell->IsShown() || cell->view().section != section)
                continue;
            Frect rect;
            cell->GetAbsoluteRect(rect);
            rect.getcenter(at);
            return true;
        }
    }
    return false;
}

bool CUIActorMenu::GridsCovered() const
{
    return (m_compare_wnd && m_compare_wnd->IsShown()) || (m_container_wnd && m_container_wnd->IsShown()) ||
        std::ranges::any_of(m_inventory_tools, &CUIInventoryToolbar::SortModesShown);
}

bool CUIActorMenu::TryHotkey(EHotkeyTrigger trigger, int key)
{
    const u8 window = HotkeyWindow();
    if (!window || CUIDragDropListEx::m_drag_item || m_UIPropertiesBox->IsShown())
        return false;
    // a key works wherever the cursor is; a click only on the grids
    const bool mouse = trigger != EHotkeyTrigger::Key;
    if (mouse && (OverHotkeysPanel() || GridsCovered()))
        return false;
    const SInventoryHotkey* hotkey = inventory_hotkeys::find(trigger, window, key);
    return hotkey && RunWindowAction(hotkey->action, CellUnderCursor());
}

CUICellItem* CUIActorMenu::CellOfItem(u16 id)
{
    for (CUIDragDropListEx* list : m_pLists)
    {
        if (!list)
            continue;
        for (CUIWindow* w : list->GetContainer()->GetChildWndList())
        {
            CUICellItem* cell = static_cast<CUICellItem*>(w);
            if (cell->id() == id)
                return cell;
            for (u32 i = 0; i < cell->ChildsCount(); ++i)
            {
                if (cell->Child(i)->id() == id)
                    return cell;
            }
        }
    }
    return nullptr;
}

void CUIActorMenu::RunPendingHover()
{
    if (m_pending_hover.item == ui::ItemView::NoObject)
        return;
    const SPendingHover hover = m_pending_hover;
    m_pending_hover = {};
    CUICellItem* cell = CellOfItem(hover.item);
    if (cell && !RunWindowAction(hover.action, cell))
        m_hover_refused = hover.item;
}

bool CUIActorMenu::TryHoverHotkey(CUICellItem* itm)
{
    const u8 window = HotkeyWindow();
    const SInventoryHotkey* hotkey = window ? inventory_hotkeys::find(EHotkeyTrigger::Hover, window) : nullptr;
    if (!hotkey)
    {
        // the modifiers let go: the next press acts at once, wherever the cursor is
        m_hover_cursor = {-1.0f, -1.0f};
        m_hover_refused = ui::ItemView::NoObject;
        return false;
    }
    if (!itm || itm->id() == ui::ItemView::NoObject || CUIDragDropListEx::m_drag_item || m_UIPropertiesBox->IsShown() ||
        OverHotkeysPanel() || GridsCovered())
    {
        return false;
    }
    // What is worn is never taken by a passing cursor: the way from one grid to the other crosses the slots, the belt
    // and the quick slots.
    const EDDListType list = GetListType(itm->OwnerList());
    if (list == iActorSlot || list == iActorBelt || list == iQuickSlot)
        return false;
    // an item the window refused stays where it is until the cursor is over another
    const u16 id = itm->id();
    if (id == m_hover_refused)
        return false;
    m_hover_refused = ui::ItemView::NoObject;
    const Fvector2 cursor = GetUICursor().GetCursorPosition();
    if (cursor.similar(m_hover_cursor, g_bag_keys_look->hover_still))
        return false;
    m_hover_cursor = cursor;
    m_pending_hover = {hotkey->action, id};
    return true;
}

bool CUIActorMenu::RunHotkeyAction(pcstr action) { return action && RunWindowAction(action, CellUnderCursor()); }

bool CUIActorMenu::RunWindowAction(const shared_str& action, CUICellItem* cell)
{
    // the window's own
    if (action == "toggle_panel")
    {
        ShowHotkeysPanel(!HotkeysPanelShown());
        return true;
    }
    if (action == "compare")
    {
        OpenCompare();
        return true;
    }
    if (action == "clear_picks")
    {
        const bool had = !m_picks.empty();
        ClearPicks();
        return had;
    }
    // The side the player is on, as the filters.
    if (action == "sort")
    {
        if (GridsCovered() || m_currMenuMode == mmUpgrade)
            return false;
        CloseSortModes();
        SortInventoryPane(m_turned_pane);
        return true;
    }
    const u16 id = cell ? cell->id() : ui::ItemView::NoObject;
    if (0 == strncmp(action.c_str(), "script:", 7))
        return !ui::inventory_tools().script(action.c_str() + 7, id, window_name(HotkeyWindow()));

    // an item's
    if (id == ui::ItemView::NoObject)
        return false;
    if (action == "move")
        return MoveCell(cell, true);
    if (action == "move_one")
        return MoveCell(cell, false);
    if (action == "split")
        return SplitCell(cell);
    if (action == "drop")
        return DropCell(cell, false);
    if (action == "drop_stack")
        return DropCell(cell, true);
    if (action == "pick")
    {
        TogglePick(cell);
        return true;
    }
    if (action == "use")
    {
        if (!on_the_player(GetListType(cell->OwnerList())) || m_currMenuMode == mmUpgrade)
            return false;
        SetCurrentItem(nullptr);
        InfoCurItem(nullptr);
        return !ui::inventory().use(id);
    }
    Msg("! [ui] inventory hotkey: unknown action [%s]", action.c_str());
    return false;
}

bool CUIActorMenu::SendItems(CUICellItem* cell, u32 count)
{
    const ui::Inventory& inventory = ui::inventory();
    const EDDListType from = GetListType(cell->OwnerList());
    xr_vector<u16> pile = pile_of(cell);
    pile.resize(std::min<size_t>(pile.size(), count));
    SetCurrentItem(nullptr);
    InfoCurItem(nullptr);

    bool moved = false;
    for (const u16 id : pile)
    {
        // none: a double click would use it up, or it stays
        if (inventory.way(id, from) == iInvalid || inventory.send(id, from))
            break;
        moved = true;
    }
    if (moved)
        PlaySnd(eItemToRuck);
    return moved;
}

bool CUIActorMenu::MoveCell(CUICellItem* cell, bool whole_stack)
{
    // A pile changes hands item by item; putting on is one item whatever the pile.
    return SendItems(cell, whole_stack && m_currMenuMode != mmInventory ? cell->ChildsCount() + 1 : 1);
}

bool CUIActorMenu::SplitCell(CUICellItem* cell)
{
    EInventoryPane pane;
    if (!PaneOfList(cell->OwnerList(), pane) || cell->view().quest || m_currMenuMode == mmUpgrade)
        return false;

    // A pile of items: half of it to the other side of a trade or a search.
    const bool across = m_currMenuMode != mmInventory;
    if (cell->ChildsCount() && across)
        return SendItems(cell, (cell->ChildsCount() + 1) / 2);

    const u16 id = cell->id();
    SetCurrentItem(nullptr);
    InfoCurItem(nullptr);
    if (ui::inventory_tools().halve(id, m_currMenuMode == mmDeadBodySearch))
        return false;
    // laid out now, and again once the new items have arrived
    ui::inventory().Refresh();
    RefillInventoryPane(pane);
    PlaySnd(eItemToRuck);
    return true;
}

bool CUIActorMenu::DropCell(CUICellItem* cell, bool whole_stack)
{
    if (cell->view().quest || !on_the_player(GetListType(cell->OwnerList())) || m_currMenuMode == mmUpgrade)
        return false;
    const xr_vector<u16> things = whole_stack ? pile_of(cell) : xr_vector<u16>{cell->id()};
    InfoCurItem(nullptr);
    SetCurrentItem(nullptr);
    return !ui::inventory().drop(things);
}

// -------------------------------------------------------------------------------------------------
// The comparison

bool CUIActorMenu::IsPicked(CUICellItem* cell) const
{
    const auto picked = [this](const CUICellItem* one) { return std::ranges::contains(m_picks, one->id()); };
    if (m_picks.empty())
        return false;
    bool any = picked(cell);
    for (u32 i = 0; i < cell->ChildsCount() && !any; ++i)
        any = picked(cell->Child(i));
    return any;
}

u8 CUIActorMenu::CellPickState(CUICellItem* cell)
{
    if (!cell || cell->id() == ui::ItemView::NoObject)
        return 0;
    if (m_picks.empty())
    {
        // What a trader does not buy.
        return m_currMenuMode == mmTrade && cell->view().refused ? CUIDragDropListEx::cellRefused : 0;
    }
    if (IsPicked(cell))
        return CUIDragDropListEx::cellPicked;
    return ui::inventory_tools().kind(cell->id()) != m_pick_kind ? CUIDragDropListEx::cellDimmed : 0;
}

void CUIActorMenu::TogglePick(CUICellItem* cell)
{
    if (!IsPicked(cell))
    {
        if (!PickItem(cell->id()))
            return;
    }
    else
    {
        // the cell's items leave the comparison, a pile's grouped ones too
        const xr_vector<u16> pile = pile_of(cell);
        std::erase_if(m_picks, [&](u16 id) { return std::ranges::contains(pile, id); });
        ShowPicks();
    }
    PlaySnd(eProperties);
}

bool CUIActorMenu::PickItem(u16 id)
{
    if (id == ui::ItemView::NoObject)
        return false;
    if (!std::erase(m_picks, id))
    {
        // only the kind of the first pick, and no more than a comparison takes
        const ui::InventoryTools& tools = ui::inventory_tools();
        const u8 kind = tools.kind(id);
        if ((!m_picks.empty() && kind != m_pick_kind) || m_picks.size() >= tools.most())
            return false;
        m_picks.push_back(id);
        m_pick_kind = kind;
    }
    ShowPicks();
    return true;
}

void CUIActorMenu::ClearPicks()
{
    if (m_picks.empty())
        return;
    m_picks.clear();
    m_pick_kind = 0;
    ShowPicks();
}

void CUIActorMenu::PrunePicks()
{
    const ui::Inventory& inventory = ui::inventory();
    if (m_picks.empty() || m_picks_checked == inventory.Changed())
        return;
    m_picks_checked = inventory.Changed();

    const auto here = [&](u16 id)
    {
        const auto in = [id](const ui::List<ui::ItemView>& list) { return list.Find(id) != nullptr; };
        const auto worn = [id](const auto& row)
        { return row.value.item.id == id || std::ranges::contains(row.value.with, id, &ui::ItemView::id); };
        return in(inventory.bag) || in(inventory.belt) || in(inventory.theirs) || in(inventory.sells) ||
            in(inventory.buys) || std::ranges::any_of(inventory.slots.Rows(), worn);
    };
    if (std::erase_if(m_picks, [&](u16 id) { return !here(id); }))
        ShowPicks();
}

void CUIActorMenu::ShowPicks()
{
    for (CUIDragDropListEx* list : m_pLists)
    {
        if (list)
            list->RefreshCellStates();
    }
    for (CUIInventoryToolbar* toolbar : m_inventory_tools)
    {
        toolbar->EnableAction("compare", m_picks.size() >= 2);
        toolbar->EnableAction("clear_picks", !m_picks.empty());
    }
}

void CUIActorMenu::OpenCompare()
{
    PrunePicks();
    if (!m_compare_wnd || m_picks.size() < 2)
        return;
    CloseSortModes();
    InfoCurItem(nullptr);
    m_compare_wnd->Open(m_picks);
}

void CUIActorMenu::OpenContainer(const u16 id)
{
    if (!m_container_wnd || m_currMenuMode == mmUndefined)
        return;
    SetCurrentItem(nullptr);
    CloseSortModes();
    m_container_wnd->Open(id);
}
