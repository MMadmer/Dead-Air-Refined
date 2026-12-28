// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/Screen.h"

#include "player/Actor.h"
#include "interface/GameUI.h"
#include "interface/HUDManager.h"
#include "interface/Surroundings.h"
#include "xrInterface/Stage/Narrator.h"
#include "interface/sources/HudSource.h"
#include "interface/sources/TalkSource.h"
#include "xrInterface/Model/Hud.h"
#include "xrInterface/Model/Inventory.h"
#include "xrInterface/Model/Talk.h"
#include "xrEngine/Accessibility.h"
#include "xrEngine/CustomHUD.h"
#include "item/InventoryOwner.h"
#include "alife/game_news.h"
#include "xrInterface/Views/Inventory/UIActorMenu.h"
#include "xrSound/SoundTypes.h"
#include "xrInterface/Stage/UIDialogWnd.h"
#include "xrInterface/Views/Pda/UIPdaWnd.h"
#include "xrInterface/Views/Pda/UITaskWnd.h"
#include "creature/ai/monsters/creature_moves.h"
#include "item/Grenade.h"
#include "item/inventory_holder.h"
#include "level/trajectories.h"
#include "xrNav/Crossing.h"
#include "xrUICore/Static/UIStatic.h"
#include "item/inventory_item.h"
#include "xrInterface/Stage/UIDialogHolder.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrInterface/Views/Hud/UIDangers.h"

namespace
{
CUITaskWnd* tasks()
{
    CGameUI* const ui = CurrentGameUI();
    return ui ? ui->GetPdaMenu().pUITaskWnd : nullptr;
}
} // namespace

namespace screen
{
bool exists() { return CurrentGameUI(); }

CUIStatic* notice(const pcstr id, const bool single, const float seconds)
{
    CGameUI* const ui = CurrentGameUI();
    StaticDrawableWrapper* const shown = ui ? ui->AddCustomStatic(id, single, seconds) : nullptr;
    return shown ? shown->wnd() : nullptr;
}

void show_hands(const bool shown) { HUD().SetRenderable(shown); }
collide::rq_result looked_at() { return HUD().GetCurrentRayQuery(); }

void show_crosshair(const bool shown)
{
    ui::HudCrosshair crosshair = ui::hud().crosshair;
    crosshair.shown = shown;
    ui::hud().crosshair = crosshair;
}

void spread_crosshair(const float dispersion)
{
    constexpr float steady = 0.02f, step = 0.0001f; // radians
    ui::HudCrosshair crosshair = ui::hud().crosshair;
    crosshair.spread = psHUD_Flags.test(HUD_CROSSHAIR_DYNAMIC) ? std::round(dispersion / step) * step : steady;
    ui::hud().crosshair = crosshair;
}

void close_crosshair()
{
    ui::HudCrosshair crosshair = ui::hud().crosshair;
    crosshair.spread = 0.f;
    ui::hud().crosshair = crosshair;
}

bool shows_damage() { return g_dar_damage_indicator; }
void mark_damage(const Fvector& from, const float lost) { ui::hud().Hit(from, lost); }
void mark_grenade(CGrenade& grenade) { sources::mark_grenade(grenade); }

void mark_sound(const u32 type, const Fvector& place, const float range, const IGameObject* owner)
{
    const float metres = Device.vCameraPosition.distance_to(place);
    const CActor* const player = Actor();
    // His own noise is no news to him.
    if (metres > range || !player || (owner && owner->H_Root() == player))
        return;

    const auto is = [type](u32 kind) { return (type & kind) != 0; };
    ui::HudSoundKind kind;
    if (is(SOUND_TYPE_OBJECT_EXPLODING))
        kind = ui::HudSoundKind::Blast;
    else if (is(SOUND_TYPE_SHOOTING))
        kind = ui::HudSoundKind::Shot;
    else if (is(SOUND_TYPE_BULLET_HIT))
        kind = ui::HudSoundKind::Bullet;
    else if (is(SOUND_TYPE_MONSTER))
    {
        // The people of the Zone make the sounds of monsters as well.
        if (const auto* const object = smart_cast<const CGameObject*>(owner); object && const_cast<CGameObject*>(object)->cast_base_monster())
            kind = ui::HudSoundKind::Beast;
        else
            kind = is(SOUND_TYPE_STEP) ? ui::HudSoundKind::Step : ui::HudSoundKind::Voice;
    }
    else if (is(SOUND_TYPE_WEAPON | SOUND_TYPE_ITEM | SOUND_TYPE_WORLD) && !is(SOUND_TYPE_AMBIENT | SOUND_TYPE_IDLE))
        kind = ui::HudSoundKind::Thing;
    else
        return;
    // A bullet that strikes far away threatens nobody.
    constexpr float close = 12.f;
    if (kind == ui::HudSoundKind::Bullet && metres > close)
        return;
    if (g_accessibility.sounds < u32(AccessibilityOptions::Sounds::All) && kind > ui::HudSoundKind::LastDangerous)
        return;
    ui::hud().Hear(kind, place, 1.f - metres / range);
}
void tell_surroundings()
{
    if (ui::narrator().Reads())
        ui::narrator().Answer(::tell_surroundings());
}
void turn_grenade_marks(const Fvector& around) { sources::turn_grenade_marks(around); }

void show_gait(const Gait gait)
{
    static_assert(int(Gait::Normal) == int(ui::HudGait::Normal) && int(Gait::Sprint) == int(ui::HudGait::Sprint));
    ui::hud().gait = ui::HudGait(gait);
}

bool has_dialog()
{
    CGameUI* const ui = CurrentGameUI();
    return ui && ui->TopInputReceiver();
}

void hide_dialogs()
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->HideShownDialogs();
}

void hide_top_dialog()
{
    if (has_dialog())
        CurrentGameUI()->TopInputReceiver()->HideDialog();
}

void item_taken(CInventoryItem* const /*item*/, const IInventoryHolder& /*holder*/, const bool /*viewed*/)
{
    ui::inventory().Expire();
}

void item_lost(CInventoryItem* const /*item*/) { ui::inventory().Expire(); }

void item_eaten(const bool /*to_the_end*/)
{
    ui::inventory().Expire();
    if (CGameUI* const ui = CurrentGameUI())
        ui->GetActorMenu().SetCurrentItem(nullptr);
}

bool has_quick_slots()
{
    CGameUI* const ui = CurrentGameUI();
    return ui && ui->GetActorMenu().m_pQuickSlot;
}

void refresh_quick_slots(CActor& /*actor*/) { ui::inventory().Expire(); }

void end_trade()
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->HideActorMenu();
}

void search(CActor& actor, CInventoryBox& box)
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->StartCarBody(&actor, &box);
}

void search(CActor& actor, CInventoryOwner& body)
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->StartCarBody(&actor, &body);
}

void ask_crossing(const Crossing& crossing)
{
    CGameUI* const ui = CurrentGameUI();
    if (!ui)
        return;
    const Placement back = crossing.back.value_or(Placement{});
    ui->ChangeLevel(crossing.game_vertex, crossing.level_vertex, crossing.position, crossing.angles, back.position,
        back.angles, crossing.back.has_value(), crossing.question, crossing.allowed);
}

void start_talk(const bool unbreakable)
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->StartTalk(unbreakable);
}

void refresh_questions() { ui::talk().refresh(); }
void hear_answer(const shared_str& text, const pcstr speaker) { talk::hear(text, speaker); }
bool is_heard(const CInventoryOwner& speaker) { return talk::is_heard(speaker); }

void show_news(const GAME_NEWS_DATA& news)
{
    if (CurrentGameUI())
        sources::tell_news(news);
}

void show_contacts(const bool with_sound)
{
    ui::hud().contact_came = ui::hud().contact_came + 1;
    if (with_sound)
        sources::sound_contact();
}

TaskMarks task_marks()
{
    const CUITaskWnd* const wnd = tasks();
    if (!wnd)
        return {};
    return {wnd->IsTreasuresEnabled(), wnd->IsQuestNpcsEnabled(), wnd->IsSecondaryTasksEnabled(),
        wnd->IsPrimaryObjectsEnabled()};
}

void set_task_marks(const TaskMarks& marks)
{
    CUITaskWnd* const wnd = tasks();
    if (!wnd)
        return;
    wnd->TreasuresEnabled(marks.treasures);
    wnd->QuestNpcsEnabled(marks.quest_people);
    wnd->SecondaryTasksEnabled(marks.secondary_tasks);
    wnd->PrimaryObjectsEnabled(marks.primary_objects);
}
} // namespace screen
