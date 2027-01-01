// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "Words.h"
#include "interface/sources/Sources.h"

#include "alife/alife_registry_wrappers.h"
#include "alife/game_news.h"
#include "base/factions.h"
#include "interface/sources/PdaPeople.h"
#include "interface/sources/TaskCard.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "level/GameTask.h"
#include "level/GametaskManager.h"
#include "level/map_manager.h"
#include "object/Level.h"
#include "object/relation_registry.h"
#include "player/Actor.h"
#include "player/actor_statistic_mgr.h"
#include "interface/FactionState.h"
#include "xrCore/Tuning.h"
#include "xrLocalization/StringTable.h"
#include "xrInterface/Model/PdaPages.h"
#include "xrScriptEngine/script_engine.hpp"

#include <algorithm>
#include <charconv>

namespace
{
struct PdaPages
{
    u32 tasks_every, war_every, ranks_every;
    int members_most, ranks_most, deeds, deeds_most;
    float resource_most, power_most;
    void Read(const Tuning::Section& in)
    {
        in(tasks_every, "tasks_every");
        in(war_every, "war_every");
        in(ranks_every, "ranks_every");
        in(members_most, "members_most");
        in(resource_most, "resource_most");
        in(power_most, "power_most");
        in(ranks_most, "ranks_most");
        in(deeds_most, "deeds_most", 0);
        in(deeds, "deeds", 0, deeds_most);
    }
};
const Tuning::Table<PdaPages> g_pages{"engine_pda_pages"};

// Lets a source work once in a while, and at once when it is told to.
class PdaPace
{
public:
    explicit PdaPace(const u32 PdaPages::*pause) : m_pause(pause) {}

    void Hurry() { m_done = false; }
    bool Due()
    {
        if (m_done && Device.dwTimeContinual - m_when < (*g_pages).*m_pause)
            return false;
        m_done = true;
        m_when = Device.dwTimeContinual;
        return true;
    }

private:
    const u32 PdaPages::*m_pause;
    u32 m_when{};
    bool m_done{};
};

template <class Result, class... Args>
Result ask_pda(const pcstr name, Result otherwise, Args... args)
{
    luabind::functor<Result> function;
    return GEnv.ScriptEngine->functor(name, function) ? Result(function(Args(args)...)) : otherwise;
}

ui::PersonView player_view()
{
    const CActor* const actor = Actor();
    return actor ? ui::person()(actor->object_id()).value_or(ui::PersonView{}) : ui::PersonView{};
}

// ---- the tasks
PdaPace tasks_pace{&PdaPages::tasks_every};
u32 tasks_frame{};

CMapLocation* mark_of_step(SGameTaskObjective& step)
{
    return Level().MapManager().Find(step.LinkedMapLocation());
}

SGameTaskObjective* step_of(const shared_str& task_id, const u16 step)
{
    CGameTask* const task = Level().GameTaskManager().HasGameTask(task_id, true);
    if (!task || step > task->GetObjectivesCount(true))
        return nullptr;
    return step == ROOT_TASK_OBJECTIVE ? task : &task->Objective(step);
}

ui::StepState state_of_step(const CGameTask& task, const u16 step)
{
    switch (task.ObjectiveState(step))
    {
    case eTaskStateCompleted: return ui::StepState::Done;
    case eTaskStateFail: return ui::StepState::Failed;
    default: return step == task.ActiveObjectiveIdx() ? ui::StepState::Current : ui::StepState::Ahead;
    }
}

ui::TaskView view_of_task(CGameTask& task, const bool followed)
{
    ui::TaskView view;
    view.id = task.m_ID;
    view.name = ui::plain_words(task.m_Title);
    view.icon = task.m_icon_texture_name;
    view.story = task.GetTaskType() == eTaskTypeStoryline;
    view.read = task.m_read;
    view.followed = followed;
    view.step = task.ActiveObjectiveIdx();
    if (const CMapLocation* const mark = mark_of_step(task))
    {
        view.placed = true;
        view.marked = Level().MapManager().Shows(*mark);
    }
    view.leads = task.m_map_object_id != u16(-1) && task.m_map_location.size();

    const u16 count = task.GetObjectivesCount(true);
    for (u16 i = 1; i <= count; ++i)
    {
        SGameTaskObjective& step = task.Objective(i);
        if (step.m_hidden || !step.m_Title.size())
            continue;
        const CMapLocation* const mark = mark_of_step(step);
        view.steps.push_back({i, ui::plain_words(step.m_Title), state_of_step(task, i), mark != nullptr,
            mark && Level().MapManager().Shows(*mark)});
    }
    return view;
}

void write_tasks()
{
    const KindsOfMarks& kinds = Level().MapManager().ShownKinds();
    ui::tasks().shown.Set({.treasures = kinds.treasures,
        .primary_objects = kinds.primary_objects,
        .secondary_tasks = kinds.secondary_tasks,
        .quest_people = kinds.quest_people});

    CGameTaskManager& manager = Level().GameTaskManager();
    if (tasks_frame != manager.ActualFrame())
        tasks_pace.Hurry();
    if (!tasks_pace.Due())
        return;
    tasks_frame = manager.ActualFrame();

    xr_vector<CGameTask*> shown;
    for (const SGameTaskKey& key : manager.GetGameTasks())
        if (key.game_task && key.game_task->GetTaskState() == eTaskStateInProgress)
            shown.push_back(key.game_task);
    std::ranges::stable_sort(shown, std::ranges::greater{}, &CGameTask::m_priority);

    const CGameTask* const story = manager.ActiveTask(eTaskTypeStoryline);
    const CGameTask* const side = manager.ActiveTask(eTaskTypeAdditional);
    xr_vector<ui::TaskView> views;
    views.reserve(shown.size());
    for (CGameTask* const task : shown)
        views.push_back(view_of_task(*task, task == story || task == side));
    ui::tasks().tasks.Set(std::move(views));
}

pcstr follow_task(const shared_str& id, const u16 step)
{
    CGameTaskManager& manager = Level().GameTaskManager();
    CGameTask* const task = manager.HasGameTask(id, true);
    if (!task)
        return nullptr;
    if (step == ROOT_TASK_OBJECTIVE)
        manager.SetActiveTask(task);
    else
        manager.SetActiveTask(task, step);
    task->m_read = true;
    tasks_pace.Hurry();
    return nullptr;
}

pcstr mark_task(const shared_str& id, const u16 step, const bool shown)
{
    SGameTaskObjective* const what = step_of(id, step);
    if (CMapLocation* const mark = what ? mark_of_step(*what) : nullptr)
        shown ? mark->EnableSpot() : mark->DisableSpot();
    tasks_pace.Hurry();
    return nullptr;
}

std::optional<ui::MapPlace> place_of_task(const shared_str& id, const u16 step)
{
    SGameTaskObjective* const what = step_of(id, step);
    CMapLocation* const mark = what ? mark_of_step(*what) : nullptr;
    if (!mark)
        return {};
    mark->EnableSpot();
    tasks_pace.Hurry();
    const Fvector position = mark->GetPosition();
    return ui::MapPlace{mark->GetLevelName(), {position.x, position.z}};
}

std::optional<ui::MapCard> card_of_task(const shared_str& id, const u16 step)
{
    const SGameTaskObjective* const what = step_of(id, step);
    return what ? std::optional(sources::card_of(*what)) : std::nullopt;
}

pcstr show_task_marks(const ui::MarksShown& shown)
{
    Level().MapManager().ShowKinds({.treasures = shown.treasures,
        .quest_people = shown.quest_people,
        .secondary_tasks = shown.secondary_tasks,
        .primary_objects = shown.primary_objects});
    tasks_pace.Hurry();
    ui::map().Expire();
    return nullptr;
}

// ---- the factions of other layouts
ui::FactionStanding standing_of(const shared_str& faction)
{
    FactionState state(faction);
    state.Fill();
    ui::FactionStanding view;
    view.id = state.id;
    view.name = StringTable().translate(state.name);
    view.icon = state.icon;
    view.icon_big = state.icon_big;
    view.target = StringTable().translate(state.target);
    view.target_words = StringTable().translate(state.target_desc);
    view.location = StringTable().translate(state.location);
    for (int i = 0; i < ui::FactionStanding::WarStates; ++i)
    {
        view.war_state[i] = state.war_state[i];
        view.war_state_words[i] = StringTable().translate(state.war_state_hint[i]);
    }
    view.members = state.member_count;
    view.bonus = state.bonus;
    view.goodwill = state.actor_goodwill;
    view.resource = state.resource;
    view.power = state.power;
    return view;
}

PdaPace war_pace{&PdaPages::war_every};

void write_faction_war()
{
    if (!war_pace.Due() || !Actor())
        return;
    ui::FactionWar& war = ui::faction_war();
    const shared_str own = Actor()->CharacterInfo().Community().id();
    const pcstr sides = READ_IF_EXISTS(pSettings, r_string, "actor_communities", own.c_str(), nullptr);
    xr_string our, enemy;
    if (sides && _GetItemCount(sides) == 2)
    {
        _GetItem(sides, 0, our);
        _GetItem(sides, 1, enemy);
    }
    war.our = our.empty() ? ui::FactionStanding{} : standing_of(our.c_str());
    war.enemy = enemy.empty() ? ui::FactionStanding{} : standing_of(enemy.c_str());
    war.members_most = ask_pda<int>("pda.get_max_member_count", g_pages->members_most);
    war.resource_most = ask_pda<float>("pda.get_max_resource", g_pages->resource_most);
    war.power_most = ask_pda<float>("pda.get_max_power", g_pages->power_most);
}

// ---- the ranks
PdaPace ranks_pace{&PdaPages::ranks_every};
// The numbers of the rows of the scripts, from 1, which have somebody to show.
xr_vector<int> ranked_rows;
xr_vector<u16> ranked_people;

struct Feat
{
    ui::FeatView view; // the words by the ids of their strings
    shared_str earned; // the function of the scripts that knows
    bool again{};      // it may be lost
    bool has{};
};
xr_vector<Feat> known_feats;

shared_str said(const pcstr words) { return words ? shared_str(words) : shared_str(); }

// "12. A name": the scripts of the game write the place before the name, and those without coc_rankings_get_place only there.
std::pair<std::optional<int>, std::string_view> place_and_name(const std::string_view told)
{
    int place{};
    const auto [end, error] = std::from_chars(told.data(), told.data() + told.size(), place);
    const std::string_view name = told.substr(end - told.data());
    if (error != std::errc{} || !name.starts_with(". "))
        return {std::nullopt, told};
    return {place, name.substr(2)};
}

int place_of_rank(const int row, const std::optional<int> written)
{
    return ask_pda<int>("pda.coc_rankings_get_place", written.value_or(row), row);
}

ui::RankView view_of_rank(const int row)
{
    ui::RankView view;
    view.id = u16(ask_pda<int>("pda.coc_rankings_get_id", ui::PersonView::Nobody, row));
    view.numbered = said(ask_pda<pcstr>("pda.coc_rankings_set_name", "", row));
    const auto [place, name] = place_and_name(view.numbered.size() ? view.numbered.c_str() : "");
    view.place = place_of_rank(row, place);
    view.name = xr_string(name).c_str();
    view.words = said(ask_pda<pcstr>("pda.coc_rankings_set_description", "", row));
    view.hint = StringTable().translate(ask_pda<pcstr>("pda.coc_rankings_set_hint", "", row));
    view.icon = said(ask_pda<pcstr>("pda.coc_rankings_set_icon", "", row));
    return view;
}

std::optional<ui::RankCard> card_of_rank(const int row)
{
    if (row < 0 || size_t(row) >= ranked_rows.size())
        return {};
    const int index = ranked_rows[row];
    const auto known = [index](const pcstr what) {
        return said(ask_pda<pcstr>("pda.coc_rankings_get_known", "", index, what));
    };
    const auto count = [&](const pcstr what) {
        const shared_str words = known(what);
        return words.size() ? atoi(words.c_str()) : 0;
    };
    const u16 id = u16(ask_pda<int>("pda.coc_rankings_get_id", ui::PersonView::Nobody, index));
    if (id == ui::PersonView::Nobody)
        return {};
    ui::RankCard card;
    card.person = ui::person()(id);
    card.place = place_of_rank(index, {});
    card.level = StringTable().translate(known("last_seen_level"));
    card.seen = known("last_seen_time");
    card.stalkers = count("stalkers_killed");
    card.mutants = count("mutants_killed");
    card.artefacts = count("artefacts_found");
    card.sold = count("items_sold");
    return card;
}

void read_feats()
{
    known_feats.clear();
    if (!pSettings->section_exist("achievements"))
        return;
    for (const auto& item : pSettings->r_section("achievements").Data)
    {
        const shared_str& id = item.first;
        if (!pSettings->section_exist(id))
        {
            Msg("~ Achievement section [%s] does not exist!", id.c_str());
            continue;
        }
        Feat feat;
        feat.earned = pSettings->r_string(id, "functor");
        luabind::functor<bool> earned;
        if (!GEnv.ScriptEngine->functor(feat.earned.c_str(), earned))
        {
            Msg("! Achievement [%s]: the scripts have no function [%s]", id.c_str(), feat.earned.c_str());
            continue;
        }
        feat.view = {id, pSettings->r_string(id, "name"), pSettings->r_string(id, "desc"), pSettings->r_string(id, "hint"),
            pSettings->r_string(id, "icon")};
        feat.again = READ_IF_EXISTS(pSettings, r_bool, id, "repeatable", false);
        known_feats.push_back(std::move(feat));
    }
}

void write_feats()
{
    xr_vector<ui::FeatView> earned;
    for (Feat& feat : known_feats)
    {
        if (!feat.has || feat.again)
            feat.has = ask_pda<bool>(feat.earned.c_str(), false);
        if (!feat.has)
            continue;
        ui::FeatView view = feat.view;
        for (shared_str* const words : {&view.name, &view.words, &view.hint})
            *words = StringTable().translate(*words);
        earned.push_back(std::move(view));
    }
    ui::ranks().feats.Set(std::move(earned));
}

void write_rating()
{
    ui::Ranks& ranks = ui::ranks();
    const int size = ask_pda<int>("pda.get_rankings_array_size", g_pages->ranks_most);
    xr_vector<int> rows;
    xr_vector<u16> people;
    luabind::functor<bool> shown;
    const bool known = GEnv.ScriptEngine->functor("pda.coc_rankings_can_show", shown);
    if (known)
        for (int row = 1; row <= size; ++row)
            if (shown(row))
            {
                rows.push_back(row);
                people.push_back(u16(ask_pda<int>("pda.coc_rankings_get_id", ui::PersonView::Nobody, row)));
            }
    if (rows != ranked_rows || people != ranked_people)
    {
        ranked_rows = std::move(rows);
        ranked_people = std::move(people);
        ranks.people = int(ranked_rows.size());
        ranks.counted = ranks.counted.Get() + 1;
    }
    // The row after the last is the player's own.
    if (known && shown(size + 1))
        ranks.own = view_of_rank(size + 1);
}

void write_factions_of_ranks()
{
    constexpr pcstr section = "pda_rank_communities";
    if (!pSettings->section_exist(section))
        return;
    xr_vector<ui::FactionStanding> factions;
    for (const auto& item : pSettings->r_section(section).Data)
        factions.push_back(standing_of(item.first));
    std::ranges::stable_sort(factions, std::ranges::greater{}, &ui::FactionStanding::power);
    ui::ranks().factions.Set(std::move(factions));
}

std::optional<int> deeds_asked; // by the layout

void write_ranks()
{
    if (!ranks_pace.Due() || !Actor())
        return;
    ui::Ranks& ranks = ui::ranks();
    ranks.player = player_view();
    string64 money;
    xr_sprintf(money, "%d %s", Actor()->get_money(), StringTable().GetCurrency().c_str());
    ranks.money = shared_str(money);

    xr_vector<shared_str> deeds;
    const int lines = deeds_asked.value_or(g_pages->deeds);
    deeds.reserve(lines);
    luabind::functor<pcstr> stat;
    if (GEnv.ScriptEngine->functor("pda.get_stat", stat))
        for (int i = 0; i < lines; ++i)
        {
            if (!i && ranks.dates.Get())
            {
                string128 period;
                InventoryUtilities::GetTimePeriodAsString(
                    period, sizeof(period), Level().GetStartGameTime(), Level().GetGameTime());
                deeds.push_back(period);
                continue;
            }
            deeds.push_back(StringTable().translate(said(stat(i))));
        }
    ranks.deeds = deeds;

    write_feats();
    write_rating();
    write_factions_of_ranks();
    ranks.beast_back = said(ask_pda<pcstr>("pda.get_monster_back", ""));
    ranks.beast = said(ask_pda<pcstr>("pda.get_monster_icon", ""));
    ranks.weapon = said(ask_pda<pcstr>("pda.get_favorite_weapon", ""));
}

// ---- the numbers of the player in other layouts
xr_vector<ui::DeedView> deeds_of(const shared_str& section)
{
    xr_vector<ui::DeedView> views;
    for (const SStatDetailBData& deed : Actor()->StatisticMgr().GetSection(section).data)
    {
        ui::DeedView view;
        view.name = StringTable().translate(deed.key);
        string64 number;
        if (deed.str_value.size())
            view.count = StringTable().translate(deed.str_value);
        else
        {
            xr_sprintf(number, "x%d", deed.int_count);
            view.count = number;
            xr_sprintf(number, "%d", deed.int_points);
            view.points = number;
        }
        views.push_back(view);
    }
    return views;
}

ui::DeedView deed_of_faction(const shared_str& faction)
{
    const RelationTable& reputations = factions().reputations;
    const int community = factions().communities.find(faction);
    CHARACTER_GOODWILL goodwill = RELATION_REGISTRY::GetCommunityGoodwill(community, Actor()->ID());
    goodwill += factions().communities.relation(Actor()->Community(), community);
    goodwill += reputations.relation(reputations.step(Actor()->Reputation()), reputations.step(NEUTAL_REPUTATION));

    string64 number;
    xr_sprintf(number, "%d", goodwill);
    return {StringTable().translate(faction),
        StringTable().translate(InventoryUtilities::GetGoodwillAsText(goodwill)), number,
        InventoryUtilities::GetGoodwillColor(goodwill)};
}

std::optional<int> points_of(const shared_str& section)
{
    const int points = Actor()->StatisticMgr().GetSectionPoints(section);
    return points == -1 ? std::nullopt : std::optional(points);
}

// ---- the journal
constexpr ALife::_TIME_ID journal_day = 24 * 60 * 60 * 1000;

struct ShownJournal
{
    ALife::_TIME_ID day{};
    ALife::_TIME_ID minute{}; // of the clock
    bool news{true}, talks{true};
    u32 first{}, end{}; // of the log, when the numbers were listed
    bool listed{};
    xr_vector<u32> numbers; // the newest first
} shown_journal;

ALife::_TIME_ID day_of(const ALife::_TIME_ID time) { return time - time % journal_day; }

const NewsLog* news_log()
{
    const CActor* const actor = Actor();
    return actor && actor->game_news_registry ? &actor->game_news_registry->registry().objects() : nullptr;
}

void write_journal()
{
    ui::Journal& journal = ui::journal();
    const NewsLog* const log = news_log();
    if (!log)
        return;
    const ALife::_TIME_ID now = Level().GetGameTime();
    if (!shown_journal.day)
        shown_journal.day = day_of(now);
    if (const ALife::_TIME_ID minute = now / 60000; shown_journal.minute != minute || !shown_journal.listed)
    {
        shown_journal.minute = minute;
        journal.now = InventoryUtilities::Get_GameTimeAndDate_AsString();
        journal.day = InventoryUtilities::GetDateAsString(shown_journal.day, InventoryUtilities::edpDateToDay);
    }
    journal.earlier = shown_journal.day > day_of(Level().GetStartGameTime());
    journal.later = shown_journal.day < day_of(now);
    if (shown_journal.listed && shown_journal.first == log->First() && shown_journal.end == log->End())
        return;

    shown_journal.listed = true;
    shown_journal.first = log->First();
    shown_journal.end = log->End();
    shown_journal.numbers.clear();
    for (u32 number = log->End(); number-- != log->First();)
    {
        const GAME_NEWS_DATA& news = *log->Find(number);
        const bool wanted = news.m_type == GAME_NEWS_DATA::eTalk ? shown_journal.talks : shown_journal.news;
        if (wanted && day_of(news.receive_time) == shown_journal.day)
            shown_journal.numbers.push_back(number);
    }
    journal.count = int(shown_journal.numbers.size());
    journal.told = journal.told.Get() + 1;
    journal.player = player_view();
}

// The faction whoever signed a message belongs to: scripts sign it `name, faction`.
void part_faction(ui::NewsView& view)
{
    const pcstr comma = view.caption.size() ? strrchr(view.caption.c_str(), ',') : nullptr;
    if (!comma)
        return;
    pcstr words = comma + 1;
    while (*words == ' ')
        ++words;
    const RelationTable& communities = factions().communities;
    for (int i = 0; i < communities.size(); ++i)
    {
        const shared_str name = communities.name(i);
        if (xr_strcmp(StringTable().translate(name), words))
            continue;
        view.sign = sources::sign_of_faction(name);
        if (view.sign.size())
            view.caption = xr_string(view.caption.c_str(), comma).c_str();
        return;
    }
}

ui::NewsView view_of_news(const int row)
{
    const NewsLog* const log = news_log();
    if (!log || row < 0 || size_t(row) >= shown_journal.numbers.size())
        return {};
    const GAME_NEWS_DATA* const news = log->Find(shown_journal.numbers[row]);
    if (!news)
        return {};
    ui::NewsView view;
    view.caption = StringTable().translate(news->news_caption);
    view.words = StringTable().translate(news->news_text);
    view.time = InventoryUtilities::GetTimeAsString(news->receive_time, InventoryUtilities::etpTimeToMinutes);
    view.picture = news->texture_name;
    part_faction(view);
    return view;
}

pcstr turn_journal(const int days)
{
    const ALife::_TIME_ID first = day_of(Level().GetStartGameTime()), last = day_of(Level().GetGameTime());
    ALife::_TIME_ID day = shown_journal.day ? shown_journal.day : last;
    for (int i = 0; i < _abs(days); ++i)
        day = days < 0 ? std::max(first + journal_day, day) - journal_day : day + journal_day;
    shown_journal.day = std::min(day, last);
    shown_journal.listed = false;
    return nullptr;
}
} // namespace

void sources::attach_pda_pages()
{
    tasks_pace.Hurry();
    ui::Tasks& tasks = ui::tasks();
    tasks.SetSource(write_tasks);
    tasks.follow.Set(follow_task);
    tasks.mark.Set(mark_task);
    tasks.find.Set(place_of_task);
    tasks.card.Set(card_of_task);
    tasks.show_marks.Set(show_task_marks);
    tasks.follow_two.Set([]() -> pcstr {
        Level().GameTaskManager().AllowMultipleTask(true);
        return nullptr;
    });

    ranks_pace.Hurry();
    read_feats();
    ui::Ranks& ranks = ui::ranks();
    ranks.SetSource(write_ranks);
    ranks.row.Set([](const int row) {
        return row >= 0 && size_t(row) < ranked_rows.size() ? view_of_rank(ranked_rows[row]) : ui::RankView{};
    });
    ranks.card.Set(card_of_rank);
    ranks.ask.Set([](const int deeds, const bool dated) -> pcstr {
        deeds_asked = std::clamp(deeds, 0, g_pages->deeds_most);
        ui::ranks().dates = dated;
        ranks_pace.Hurry();
        return nullptr;
    });

    war_pace.Hurry();
    ui::faction_war().SetSource(write_faction_war);

    ui::Deeds& deeds = ui::deeds();
    deeds.SetSource([] { ui::deeds().player = player_view(); });
    deeds.points.Set(points_of);
    deeds.of_section.Set(deeds_of);
    deeds.of_faction.Set(deed_of_faction);

    shown_journal = {};
    ui::Journal& journal = ui::journal();
    journal.SetSource(write_journal);
    journal.news.Set(view_of_news);
    journal.turn.Set(turn_journal);
    journal.today.Set([]() -> pcstr {
        shown_journal.day = 0;
        shown_journal.listed = false;
        return nullptr;
    });
    journal.show.Set([](const bool news, const bool talks) -> pcstr {
        shown_journal.news = news;
        shown_journal.talks = talks;
        shown_journal.listed = false;
        return nullptr;
    });

    attach_pda_people();
}

void sources::detach_pda_pages()
{
    detach_pda_people();

    ui::Journal& journal = ui::journal();
    journal.SetSource({});
    journal.news.Set({});
    journal.turn.Set({});
    journal.today.Set({});
    journal.show.Set({});

    ui::Deeds& deeds = ui::deeds();
    deeds.SetSource({});
    deeds.points.Set({});
    deeds.of_section.Set({});
    deeds.of_faction.Set({});

    ui::faction_war().SetSource({});

    ui::Ranks& ranks = ui::ranks();
    ranks.SetSource({});
    ranks.row.Set({});
    ranks.card.Set({});
    ranks.ask.Set({});
    ranks.people = 0;
    // Functions of the scripts do not outlive them.
    known_feats.clear();
    ranked_rows.clear();
    ranked_people.clear();

    ui::Tasks& tasks = ui::tasks();
    tasks.SetSource({});
    tasks.follow.Set({});
    tasks.mark.Set({});
    tasks.find.Set({});
    tasks.card.Set({});
    tasks.show_marks.Set({});
    tasks.follow_two.Set({});
    tasks.tasks.Clear();
}

void sources::forget_scripts()
{
    for (Feat& feat : known_feats)
        feat.has = false;
}
