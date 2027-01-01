// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

#include "xrInterface/Model/Hud.h"
#include "xrInterface/Views/Hud/UIDangers.h"
#include "xrInterface/Views/Hud/UIHudAim.h"
#include "xrInterface/Views/Hud/UIMainIngameWnd.h"
#include "xrInterface/Views/Hud/UIMessagesWindow.h"
#include "xrInterface/Views/Hud/UINotice.h"
#include "xrInterface/Views/Hud/UIWeaponWheel.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
// Open, with every place empty; the model of the game stays as it is.
CUIWindow* make_weapon_wheel()
{
    static ui::Wheel s_wheel;
    xr_vector<ui::WheelPlace> places;
    for (u8 i = 0; i < u8(ui::WheelSlot::Count); ++i)
        places.emplace_back().slot = ui::WheelSlot(i);
    s_wheel.places.Set(std::move(places));
    auto* const wheel = xr_new<CUIWeaponWheel>(s_wheel);
    wheel->Open();
    return wheel;
}

// What scripts put over the world, one of a kind; two of them speak.
CUIWindow* make_notices()
{
    CUIXml xml;
    xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_custom_msgs.xml");
    auto* const window = xr_new<CUIWindow>("notices");
    window->SetWndSize({UI_BASE_WIDTH, UI_BASE_HEIGHT});
    static constexpr std::pair<pcstr, pcstr> samples[] = {
        {"hud_timer", "12:30"},
        {"hud_timer_text", "st_autosave"},
        {"not_enough_money_mine", "st_not_enough_money"},
        {"answer_stealth_off", nullptr},
        {"closecaption_1", "zat_a2_base_megaphone_2"},
        {"cs_subtitles_object", "zat_a2_base_megaphone_1"},
    };
    for (const auto& [node, words] : samples)
    {
        if (!xml.NavigateToNode(node))
            continue;
        CUIStatic* const notice = CUINotice::Create(xml, node);
        if (words)
            notice->SetTextST(words);
        notice->StayAwake(true);
        notice->SetAutoDelete(true);
        window->AttachChild(notice);
    }
    return window;
}

// All there may be at once. While a game fills the model it stays as the game has it.
void tell_hud()
{
    ui::Hud& hud = ui::hud();
    if (hud.HasSource())
        return;
    const shared_str words = StringTable().translate("st_no_active_task");

    hud.alive = true;
    hud.told = true;
    hud.health = 0.2f;
    hud.stamina = 0.6f;
    std::array<ui::HudDegree, size_t(ui::HudSign::Count)> signs;
    signs.fill(ui::HudDegree::High);
    hud.signs = signs;
    std::array<ui::HudBoostView, size_t(ui::HudBoost::Count)> boosts;
    boosts.fill({.left = 95, .whole = 120});
    hud.boosts = boosts;
    ui::HudWeapon weapon;
    weapon.rounds = 24;
    weapon.total = 180;
    weapon.kinds = {24, 60, 120};
    weapon.burst = ui::HudWeapon::Unlimited;
    hud.weapon = weapon;

    ui::HudTip tip;
    tip.object = 1;
    tip.text = words;
    tip.act = ui::HudAct::Search;
    tip.drag_key = SDL_SCANCODE_LSHIFT;
    hud.tip = tip;
    hud.aim = ui::HudAim{.relation = ui::HudRelation::Friend, .name = words, .metres = 12};
    hud.crosshair = ui::HudCrosshair{.shown = true, .spread = 0.01f, .length = 0.004f, .nearest = 0.004f, .farthest = 0.05f};
    hud.clock = "14:20";
    hud.contacts = 2;

    using enum ui::HudStepState;
    hud.tasks.Set({
        {.story = true, .title = words, .steps = {{words, Done}, {words, Failed}, {words, Now}, {words, Ahead}}},
        {.story = false, .title = words, .steps = {{words, Done}, {words, Now}}},
    });
    hud.tasks_shown = true;

    hud.hits.Clear();
    hud.Hit({1.f, 0.f, 0.f}, 0.3f);
    hud.grenades.Set({{1, 0.8f}});
    hud.news.Clear();
    for (const ui::HudNewsKind kind : {ui::HudNewsKind::Message, ui::HudNewsKind::TaskNew, ui::HudNewsKind::TaskDone,
             ui::HudNewsKind::Money})
        hud.Tell({.kind = kind, .caption = words, .text = words, .texture = "ui_inGame2_Dengi_otdani",
            .count = kind == ui::HudNewsKind::Money ? 4500 : 0, .seconds = 30.f});
}

template <typename Window>
CUIWindow* make_hud()
{
    tell_hud();
    auto* const window = xr_new<Window>();
    if constexpr (std::is_same_v<Window, CUIMainIngameWnd>)
        window->Init();
    return window;
}

constexpr SScreen hud_screens[] = {
    {"hud", "maingame.xml", make_hud<CUIMainIngameWnd>},
    {"hud_news", "messages_window.xml", make_hud<CUIMessagesWindow>},
    {"hud_aim", "ui_hud_aim.xml", make_hud<CUIHudAim>},
    {"hud_dangers", "ui_theme.xml", make_hud<CUIDangers>},
    {"notices", "ui_custom_msgs.xml", make_notices},
    {"weapon_wheel", "ui_weapon_wheel.xml", make_weapon_wheel},
};
} // namespace

extern const std::span<const SScreen> g_screens_hud;
const std::span<const SScreen> g_screens_hud{hud_screens};
