// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "object/Screen.h"

#include "player/Actor.h"
#include "interface/GameUI.h"
#include "interface/HUDManager.h"
#include "item/InventoryOwner.h"
#include "alife/game_news.h"
#include "interface/ui/UIActorMenu.h"
#include "interface/ui/UIArtefactPanel.h"
#include "interface/ui/UIDialogWnd.h"
#include "interface/ui/UIDragDropReferenceList.h"
#include "interface/ui/UIMainIngameWnd.h"
#include "interface/ui/UIMotionIcon.h"
#include "interface/ui/UIPdaWnd.h"
#include "interface/ui/UITalkWnd.h"
#include "interface/ui/UITaskWnd.h"
#include "creature/ai/monsters/creature_moves.h"
#include "item/Grenade.h"
#include "item/inventory_holder.h"
#include "level/trajectories.h"
#include "xrNav/Crossing.h"
#include "base/xrMessages.h"
#include "xrUICore/Static/UIStatic.h"
#include "item/inventory_item.h"
#include "interface/UIDialogHolder.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrUICore/Windows/UIWindow.h"
#include "interface/ui/UIDamageIndicator.h"

namespace
{
CUITaskWnd* tasks()
{
    CGameUI* const ui = CurrentGameUI();
    return ui ? ui->GetPdaMenu().pUITaskWnd : nullptr;
}

CUITalkWnd* shown_talk()
{
    CGameUI* const ui = CurrentGameUI();
    return ui && ui->TalkMenu->IsShown() ? ui->TalkMenu : nullptr;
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
void show_crosshair(const bool shown) { HUD().ShowCrosshair(shown); }

void spread_crosshair(const float dispersion) { HUD().SetCrosshairDisp(dispersion, 0.02f); }
#ifdef DEBUG
void spread_first_bullet(const float dispersion) { HUD().SetFirstBulletCrosshairDisp(dispersion); }
#endif
void close_crosshair() { HUD().SetCrosshairDisp(0.f); }
bool shows_damage() { return g_dar_damage_indicator; }
void mark_damage(const Fvector& from, const float lost) { HUD().DamageMarked(from, lost); }
void mark_hit(const Fvector& from) { HUD().HitMarked(from); }
void mark_grenade(CGrenade& grenade) { HUD().AddGrenade_ForMark(&grenade); }
void turn_grenade_marks(Fvector& around) { HUD().Update_GrenadeView(around); }

void show_gait(const Gait gait)
{
    static constexpr CUIMotionIcon::EState states[] = {CUIMotionIcon::stNormal, CUIMotionIcon::stCrouch,
        CUIMotionIcon::stCreep, CUIMotionIcon::stClimb, CUIMotionIcon::stRun, CUIMotionIcon::stSprint};
    if (CGameUI* const ui = CurrentGameUI())
        ui->UIMainIngameWnd->MotionIcon()->ShowState(states[size_t(gait)]);
}

void show_artefacts(const xr_vector<const CArtefact*>& belt)
{
    CGameUI* const ui = CurrentGameUI();
    if (ui && ui->UIMainIngameWnd->UIArtefactPanel)
        ui->UIMainIngameWnd->UIArtefactPanel->InitIcons(belt);
}

void show_medicines(const vitals::Medicines& medicines)
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->UIMainIngameWnd->UpdateBoosterIndicators(medicines);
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

void item_taken(CInventoryItem* const item, const IInventoryHolder& holder, const bool viewed)
{
    CGameUI* const ui = CurrentGameUI();
    if (!ui)
        return;
    const CUIActorMenu& menu = ui->GetActorMenu();
    if (viewed || (menu.GetMenuMode() == mmDeadBodySearch && menu.Searched() == &holder))
        ui->OnInventoryAction(item, GE_OWNERSHIP_TAKE);
}

void item_lost(CInventoryItem* const item)
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->OnInventoryAction(item, GE_OWNERSHIP_REJECT);
}

void item_eaten(const bool to_the_end)
{
    CGameUI* const ui = CurrentGameUI();
    if (!ui)
        return;
    if (to_the_end)
        ui->GetActorMenu().RefreshCurrentItemCell();
    ui->GetActorMenu().SetCurrentItem(nullptr);
}

bool has_quick_slots()
{
    CGameUI* const ui = CurrentGameUI();
    return ui && ui->GetActorMenu().m_pQuickSlot;
}

void refresh_quick_slots(CActor& actor)
{
    if (has_quick_slots())
        CurrentGameUI()->GetActorMenu().m_pQuickSlot->ReloadReferences(&actor);
}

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

void stop_talk()
{
    if (CUITalkWnd* const talk = shown_talk())
        talk->Stop();
}

void refresh_questions()
{
    if (CUITalkWnd* const talk = shown_talk())
        talk->NeedUpdateQuestions();
}

void hear_answer(const shared_str& text, const pcstr speaker)
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->TalkMenu->AddAnswer(text, speaker);
}

bool is_heard(const CInventoryOwner& speaker)
{
    CUITalkWnd* const talk = shown_talk();
    return talk && talk->OthersInvOwner() == &speaker && talk->playing_sound();
}

void refresh_pda()
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->UpdatePda();
}

void show_news(const GAME_NEWS_DATA& news)
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->UIMainIngameWnd->ReceiveNews(&news);
}

void show_contacts(const bool with_sound)
{
    if (CGameUI* const ui = CurrentGameUI())
        ui->UIMainIngameWnd->AnimateContacts(with_sound);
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
