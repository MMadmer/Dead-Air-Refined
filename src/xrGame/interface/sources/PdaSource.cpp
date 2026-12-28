// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "Words.h"
#include "interface/sources/Sources.h"

#include "base/date_text.h"
#include "interface/GameUI.h"
#include "interface/MapSpotsFile.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "interface/ui/UIScriptWnd.h"
#include "interface/xms_pda.h"
#include "item/InventoryOwner.h"
#include "level/GameTask.h"
#include "level/GametaskManager.h"
#include "object/Level.h"
#include "object/character_info.h"
#include "player/Actor.h"
#include "player/da_pda3d.h"
#include "xrEngine/StringTable/StringTable.h"
#include "xrInterface/Model/Pda.h"
#include "xrInterface/Views/Hud/UIMainIngameWnd.h"
#include "xrUICore/ui_base.h"
#include "xrScriptEngine/script_engine.hpp"

namespace
{
CActor* pda_owner() { return smart_cast<CActor*>(Level().CurrentEntity()); }

void write_pda()
{
    static constexpr u64 minute = 60'000;
    static u64 told = 0;

    ui::Pda& pda = ui::pda();
    if (const u64 now = Level().GetGameTime() / minute; now != told || !pda.time->size())
    {
        told = now;
        pda.time = GetGameTimeAsString(InventoryUtilities::etpTimeToMinutes);
        pda.date = GetGameDateAsString(InventoryUtilities::edpDateToDay, '.', true);
    }
    pda.dark = da_pda3d::dark();
    pda.interference = iFloor(da_pda3d::torn() * 100.f);
}

pcstr shown(const bool now)
{
    // The scripts may open a window of their own: it is laid out for the screen, not for the glass of the device.
    const UINarrowCanvas screen(false);
    if (CActor* const actor = pda_owner())
    {
        // Of the moment only: the callback of the scripts would make every rating anew.
        actor->CInventoryOwner::OnDisableInfo(now ? "ui_pda_hide" : "ui_pda");
        actor->CInventoryOwner::OnReceiveInfo(now ? "ui_pda" : "ui_pda_hide");
    }
    if (!now)
        CurrentGameUI()->UIMainIngameWnd->SetFlashIconState_(CUIMainIngameWnd::efiPdaTask, false);
    return nullptr;
}

CUIWindow* script_page(const shared_str& section)
{
    if (section == "eptRanking")
    {
        luabind::functor<void> calculate;
        if (GEnv.ScriptEngine->functor("pda.calculate_rankings", calculate))
            calculate();
    }
    luabind::functor<CUIDialogWndEx*> page;
    if (!GEnv.ScriptEngine->functor("pda.set_active_subdialog", page))
        return nullptr;
    CUIDialogWndEx* const made = page(section.c_str());
    return made;
}

pcstr opened(const shared_str& section)
{
    InventoryUtilities::SendInfoToActor(section.c_str());
    if (section == "eptStatistics")
        InventoryUtilities::SendInfoToActor("ui_pda_actor_info"); // Shadow of Chernobyl
    return nullptr;
}

pcstr canvas_changed()
{
    luabind::functor<void> forget;
    if (GEnv.ScriptEngine->functor("dead_air_x64_pda3d.forget_pages", forget))
        forget();
    return nullptr;
}

std::optional<ui::PdaPageFile> page_file()
{
    if (const XMS::Module* const owner = XmsPda::Owner())
        return ui::PdaPageFile{owner->id.c_str(), owner->pda_layout.c_str()};
    return {};
}

pcstr dress_marks(const pcstr patch, const shared_str& module)
{
    if (!g_pGameLevel)
        return nullptr;
    Level().MapSpots().SetPatch(patch, module.c_str());
    if (patch[0])
        Msg("* XMS PDA: [%s] the layout restyles the map spots", module.c_str());
    return nullptr;
}

pcstr page_act(const xr_string& act, const xr_string& item, const int row)
{
    luabind::functor<void> run;
    if (!GEnv.ScriptEngine->functor("xms_pda.on_action", run))
        return nullptr;
    const UINarrowCanvas screen(false);
    try
    {
        run(act.c_str(), item.c_str(), row);
    }
    catch (...)
    {
        Msg("! XMS PDA: action [%s] failed", act.c_str());
    }
    return nullptr;
}

std::optional<shared_str> word(const xr_string& name)
{
    const CActor* const actor = pda_owner();
    if (name == "time")
        return ui::pda().time;
    if (name == "date")
        return ui::pda().date;
    if (name == "level")
        return StringTable().translate(Level().name());
    if (name == "task")
    {
        const CGameTask* const task = Level().GameTaskManager().ActiveTask();
        return task ? ui::plain_words(task->m_Title) : shared_str{""};
    }
    if (name == "actor" || name == "money" || name == "rank" || name == "community")
    {
        if (!actor)
            return shared_str{name == "money" ? "0" : ""};
        if (name == "actor")
            return shared_str{actor->Name()};
        if (name == "rank")
            return shared_str{InventoryUtilities::GetRankAsText(actor->Rank())};
        if (name == "community")
            return StringTable().translate(actor->CharacterInfo().Community().id());
        string32 money;
        xr_sprintf(money, "%u", actor->get_money());
        return shared_str{money};
    }
    xr_string kept;
    if (XmsPda::GetVar(name.c_str(), kept))
        return shared_str{kept.c_str()};
    return {};
}
} // namespace

void sources::attach_pda()
{
    ui::Pda& pda = ui::pda();
    pda.SetSource(&write_pda);
    pda.shown.Set(&shown);
    pda.script_page.Set(&script_page);
    pda.opened.Set(&opened);
    pda.canvas_changed.Set(&canvas_changed);

    pda.toggle_device.Set(&da_pda3d::toggle);
    pda.hide_device.Set([] {
        const bool on_device = da_pda3d::window_shown();
        da_pda3d::hide_window();
        return on_device;
    });
    pda.at_face.Set(&da_pda3d::ui_focused);
    pda.lower.Set([]() -> pcstr {
        da_pda3d::request_unzoom();
        return nullptr;
    });
    pda.push_stick.Set([](const Fvector2& by) -> pcstr {
        da_pda3d::joystick_accum(by.x, by.y);
        return nullptr;
    });
    pda.press_stick.Set([]() -> pcstr {
        da_pda3d::joystick_click();
        return nullptr;
    });

    pda.page_file.Set(&page_file);
    pda.page_lives.Set([](CUIPdaLayout* const page) -> pcstr {
        XmsPda::SetLive(page);
        return nullptr;
    });
    pda.dress_marks.Set(&dress_marks);
    pda.page_act.Set(&page_act);
    pda.word.Set(&word);
    pda.keep_word.Set([](const xr_string& name, const xr_string& value) -> pcstr {
        XmsPda::SetVar(name.c_str(), value.c_str());
        return nullptr;
    });
}

void sources::detach_pda()
{
    ui::Pda& pda = ui::pda();
    pda.SetSource({});
    pda.shown.Set({});
    pda.script_page.Set({});
    pda.opened.Set({});
    pda.canvas_changed.Set({});
    pda.toggle_device.Set({});
    pda.hide_device.Set({});
    pda.at_face.Set({});
    pda.lower.Set({});
    pda.push_stick.Set({});
    pda.press_stick.Set({});
    pda.page_file.Set({});
    pda.page_lives.Set({});
    pda.dress_marks.Set({});
    pda.page_act.Set({});
    pda.word.Set({});
    pda.keep_word.Set({});
}
