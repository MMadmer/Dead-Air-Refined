// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What configs\gameplay says of infos, articles, dialogs, persons and tasks. The original game's files are told whole: their
// golden is the word of the released engine, against which this file compiles as well.
#if __has_include("xrGame/base/definitions.h")
#include "xrGame/StdAfx.h"

#include "xrGame/alife/InfoPortion.h"
#include "xrGame/base/character_definitions.h"
#include "xrGame/object/dialog_definitions.h"
#include "xrGame/level/encyclopedia_article.h"
#include "xrGame/base/factions.h"
#include "xrGame/base/task_definitions.h"
#include "xrScriptEngine/script_engine.hpp"
#else
// The game's headers name their neighbours by the file alone.
#pragma include_alias("InfoPortionDefs.h", "xrServerEntities/InfoPortionDefs.h")
#pragma include_alias("PHSynchronize.h", "xrServerEntities/PHSynchronize.h")
#pragma include_alias("ai_sounds.h", "xrServerEntities/ai_sounds.h")
#pragma include_alias("alife_space.h", "xrServerEntities/alife_space.h")
#pragma include_alias("character_info.h", "xrServerEntities/character_info.h")
#pragma include_alias("character_info_defs.h", "xrServerEntities/character_info_defs.h")
#pragma include_alias("inventory_space.h", "xrServerEntities/inventory_space.h")
#pragma include_alias("restriction_space.h", "xrServerEntities/restriction_space.h")
#pragma include_alias("shared_data.h", "xrServerEntities/shared_data.h")
#pragma include_alias("xml_str_id_loader.h", "xrServerEntities/xml_str_id_loader.h")
#pragma include_alias("xrMessages.h", "xrServerEntities/xrMessages.h")
#pragma include_alias("xrServer_Objects_ALife.h", "xrServerEntities/xrServer_Objects_ALife.h")
#pragma include_alias("xrServer_Objects_ALife_Items.h", "xrServerEntities/xrServer_Objects_ALife_Items.h")
#pragma include_alias("xrServer_Space.h", "xrServerEntities/xrServer_Space.h")
#include "xrGame/StdAfx.h"

#include "xrGame/InfoPortion.h"
#include "xrGame/PhraseDialog.h"
#include "xrGame/encyclopedia_article.h"
#include "xrServerEntities/character_info.h"
#include "xrServerEntities/specific_character.h"
#endif
#include "xrEngine/StringTable/StringTable.h"

#include "check.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>

namespace
{
using Strings = std::vector<std::string>;

// The functions and the infos of an info, a dialog or a phrase.
struct Script
{
    Strings preconditions, actions, has, lacks, gives, takes;
};
struct Info
{
    std::string id;
    Strings takes, articles, hides, tasks, dialogs;
    Script script;
};
struct Article
{
    std::string id;
    int type{};
};
struct Phrase
{
    std::string id, text, script_text;
    int goodwill{};
    bool final{};
    Script script;
    Strings next;
};
struct Dialog
{
    std::string id, caption, builder;
    int priority{};
    Script script;
    std::vector<Phrase> phrases; // the ones a talk can come to, by id
};
struct Profile
{
    std::string id, character, kind;
    int rank{}, reputation{};
};
struct Character
{
    std::string id, name, bio, supplies, voice, wounds, terrain, visual, start, icon, community, kind;
    Strings dialogs;
    float panic{}, hit{};
    int crouch{}, rank{}, reputation{};
    bool mechanic{}, barter{}, no_random{}, team_default{}, endless{};
    unsigned min_money{}, max_money{};
};

std::string of(pcstr text) { return text ? text : ""; }
std::string of(const shared_str& text) { return of(text.c_str()); }
std::string of(const xr_string& text) { return text.c_str(); }
Strings of(const xr_vector<shared_str>& list)
{
    Strings all;
    for (const shared_str& one : list)
        all.push_back(of(one));
    return all;
}

#if __has_include("xrGame/base/definitions.h")
void start()
{
    static const bool started = [] {
        const auto folder = tests::scratch_path() / "gamedata/configs/gameplay";
        std::filesystem::create_directories(folder);
        std::ofstream(folder / "game_tasks.xml", std::ios::binary) << R"(<game_tasks>
<game_task id="find" prio="12">
    <title>find_title</title>
    <objective>
        <text>find_text</text>
        <icon>find_icon</icon>
        <article>find_article</article>
        <map_location_type hint="find_hint">find_spot</map_location_type>
        <map_location_hidden>1</map_location_hidden>
        <object_story_id>somebody</object_story_id>
        <infoportion_complete>found</infoportion_complete>
        <infoportion_complete>told</infoportion_complete>
        <infoportion_fail>lost</infoportion_fail>
        <infoportion_set_complete>known</infoportion_set_complete>
        <infoportion_set_fail>forgotten</infoportion_set_fail>
        <function_complete>quest.is_found</function_complete>
        <function_fail>quest.is_lost</function_fail>
        <function_call_complete>quest.pay</function_call_complete>
        <function_call_fail>quest.blame</function_call_fail>
    </objective>
    <objective>
        <text>step_text</text>
        <icon>step_icon</icon>
    </objective>
</game_task>
<game_task id="bare"/>
<game_task id="find">
    <title>another_title</title>
</game_task>
<game_task>
    <title>nameless</title>
</game_task>
</game_tasks>
)";
        std::ofstream(folder / "small_dialogs.xml", std::ios::binary) << R"(<game_dialogs>
<dialog id="talk" priority="3">
    <caption>talk_caption</caption>
    <has_info>met</has_info>
    <phrase_list>
        <phrase id="0">
            <next>1</next>
            <next>nowhere</next>
            <next>2</next>
        </phrase>
        <phrase id="1">
            <text>yes</text>
            <goodwill>50</goodwill>
            <is_final>1</is_final>
        </phrase>
        <phrase id="1">
            <text>again</text>
        </phrase>
        <phrase id="2">
            <script_text>quest.answer</script_text>
            <next>0</next>
        </phrase>
    </phrase_list>
</dialog>
<dialog id="without_a_beginning">
    <phrase_list>
        <phrase id="1">
            <text>late</text>
        </phrase>
    </phrase_list>
</dialog>
<dialog id="made" priority="2">
    <caption>made_caption</caption>
    <has_info>met</has_info>
    <init_func>quest.make</init_func>
</dialog>
</game_dialogs>
)";
        tests::start_file_system();
        return true;
    }();
    (void)started;
}

bool mount()
{
    start();
    if (!tests::mount_game(true))
        return false;
    tests::read_settings();
    return true;
}

void read_all()
{
    StringTable().Init();
    read_infos();
    read_articles();
    read_dialogs();
    read_factions();
    read_characters();
}

// The helper keeps its lists to itself.
template <int Place>
struct List
{
    friend const xr_vector<shared_str>& list_of(const CDialogScriptHelper& helper, List);
};
template <int Place, xr_vector<shared_str> CDialogScriptHelper::*Member>
struct OpenList
{
    friend const xr_vector<shared_str>& list_of(const CDialogScriptHelper& helper, List<Place>) { return helper.*Member; }
};
template struct OpenList<0, &CDialogScriptHelper::m_preconditions>;
template struct OpenList<1, &CDialogScriptHelper::m_actions>;
template struct OpenList<2, &CDialogScriptHelper::m_has_infos>;
template struct OpenList<3, &CDialogScriptHelper::m_lacks_infos>;
template struct OpenList<4, &CDialogScriptHelper::m_gives_infos>;
template struct OpenList<5, &CDialogScriptHelper::m_takes_infos>;

Script script_of(const CDialogScriptHelper& helper)
{
    return {of(list_of(helper, List<0>())), of(list_of(helper, List<1>())), of(list_of(helper, List<2>())),
        of(list_of(helper, List<3>())), of(list_of(helper, List<4>())), of(list_of(helper, List<5>()))};
}

size_t infos() { return info_definitions().size(); }
size_t articles() { return article_definitions().size(); }
size_t dialogs() { return dialog_definitions().size(); }
size_t profiles() { return profile_definitions().size(); }
size_t characters() { return character_definitions().size(); }

Info info(size_t i)
{
    const InfoDefinition& one = info_definitions()[i];
    return {of(one.id), of(one.disables), of(one.articles), of(one.outdated_articles), of(one.tasks), of(one.dialogs),
        script_of(one.script)};
}

Article article(size_t i)
{
    const ArticleDefinition& one = article_definitions()[i];
    return {of(one.id), one.type};
}

Dialog dialog(size_t i)
{
    const DialogDefinition& one = dialog_definitions()[i];
    Dialog result{of(one.id), of(one.caption), of(one.builder), one.priority, script_of(one.script)};
    std::vector<const CPhrase*> reached;
    if (const CPhrase* first = one.phrases.find("0"))
        reached.push_back(first);
    for (size_t at = 0; at < reached.size(); ++at)
    {
        const CPhrase& phrase = *reached[at];
        Phrase& told = result.phrases.emplace_back();
        told = {of(phrase.id), of(phrase.text), of(phrase.script_text), phrase.goodwill, phrase.ends_talk,
            script_of(phrase.script)};
        for (const CPhrase* next : phrase.next)
        {
            told.next.push_back(of(next->id));
            if (std::ranges::find(reached, next) == reached.end())
                reached.push_back(next);
        }
    }
    std::ranges::sort(result.phrases, {}, &Phrase::id);
    return result;
}

Profile profile(size_t i)
{
    const ProfileDefinition& one = profile_definitions()[i];
    if (one.character.size())
        return {of(one.id), of(one.character)};
    return {of(one.id), "", of(one.kind), one.rank, one.reputation};
}

Character character(size_t i)
{
    const CharacterDefinition& one = character_definitions()[i];
    Character c;
    c.id = of(one.id);
    c.name = of(one.name);
    c.bio = of(StringTable().translate(one.bio));
    c.supplies = of(one.supplies);
    c.voice = of(one.voice);
    c.wounds = of(one.critical_wound_weights);
    c.terrain = of(one.terrain);
    c.visual = of(one.visual);
    c.start = of(one.start_dialog);
    c.icon = of(one.icon);
    c.community = of(factions().communities.name(one.community));
    c.kind = of(one.kind);
    c.dialogs = of(one.actor_dialogs);
    c.panic = one.panic_threshold;
    c.hit = one.hit_probability_factor;
    c.crouch = one.crouch_type;
    c.rank = one.rank;
    c.reputation = one.reputation;
    c.mechanic = one.mechanic;
    c.barter = one.barter;
    c.no_random = one.no_random;
    c.team_default = one.team_default;
    c.endless = one.endless_money;
    c.min_money = one.min_money;
    c.max_money = one.max_money;
    return c;
}
#else
bool mount()
{
    if (!tests::game_folder())
        return tests::skip("needs --game"), false;
    const auto path = std::filesystem::temp_directory_path() / std::format("grizzly_golden_{}", GetCurrentProcessId());
    std::filesystem::create_directories(path / "database");
    const std::string config = path.string() + "\\fsgame.ltx";
    std::ofstream(config, std::ios::binary) << "$app_data_root$ = false|false|$fs_root$|appdata\\\n"
                                               "$logs$ = false|false|$app_data_root$|logs\\\n"
                                               "$game_saves$ = false|false|$app_data_root$|savedgames\\\n"
                                               "$game_data$ = true|false|$fs_root$|gamedata\\\n"
                                               "$game_config$ = true|false|$game_data$|configs\\\n"
                                               "$game_scripts$ = true|false|$game_data$|scripts\\\n";
    FS._initialize(config.c_str());
    for (const char* name : {"configs.xdb0", "xtra.xdb0"})
        std::filesystem::copy_file(std::filesystem::path(tests::game_folder()) / "database" / name, path / "database" / name);
    FS.append_path("$game_database$", ((path / "database").string() + "\\").c_str(), nullptr, true);
    string_path file;
    pSettings = xr_new<CInifile>(FS.update_path(file, "$game_config$", "system.ltx"));
    pSettingsGrizzly = pSettings;
    return true;
}

struct ScriptProbe : CDialogScriptHelper
{
    static Script of_helper(const CDialogScriptHelper& h)
    {
        return {of(h.Preconditions()), of(h.Actions()), of(h.*(&ScriptProbe::m_HasInfo)), of(h.*(&ScriptProbe::m_DontHasInfo)),
            of(h.*(&ScriptProbe::m_GiveInfo)), of(h.*(&ScriptProbe::m_DisableInfo))};
    }
};
struct PhraseProbe : CPhrase
{
    static std::string script(const CPhrase& p) { return of(p.*(&PhraseProbe::m_script_text_id)); }
};
struct DialogProbe : CPhraseDialog
{
    const SPhraseDialogData& all() { return *data(); }
};
struct CharacterProbe : CSpecificCharacter
{
    const SSpecificCharacterData& all() { return *data(); }
};
struct ProfileProbe : CCharacterInfo
{
    const SCharacterProfile& all() { return *data(); }
};

const SInfoPortionData* opened(const CInfoPortion& info);
template <const SInfoPortionData* (CInfoPortion::*Data)() const>
struct Opened
{
    friend const SInfoPortionData* opened(const CInfoPortion& info) { return (info.*Data)(); }
};
template struct Opened<&CInfoPortion::info_data>;

void read_all()
{
    StringTable().Init();
    CInfoPortion::InitInternal(false, true);
    CEncyclopediaArticle::InitInternal(false, true);
    CPhraseDialog::InitInternal();
    CCharacterInfo::InitInternal();
    CSpecificCharacter::InitInternal();
    CHARACTER_COMMUNITY::InitInternal();
    CHARACTER_RANK::InitInternal();
    CHARACTER_REPUTATION::InitInternal();
}

size_t infos() { return CInfoPortion::GetMaxIndex() + 1; }
size_t articles() { return CEncyclopediaArticle::GetMaxIndex() + 1; }
size_t dialogs() { return CPhraseDialog::GetMaxIndex() + 1; }
size_t profiles() { return CCharacterInfo::GetMaxIndex() + 1; }
size_t characters() { return CSpecificCharacter::GetMaxIndex() + 1; }

Info info(size_t i)
{
    const shared_str id = CInfoPortion::IndexToId(int(i));
    CInfoPortion one;
    one.Load(id);
    return {of(id), of(one.DisableInfos()), of(one.Articles()), of(one.ArticlesDisable()), of(one.GameTasks()),
        of(one.DialogNames()), ScriptProbe::of_helper(opened(one)->m_InfoScriptHelper)};
}

Article article(size_t i)
{
    const ITEM_DATA* item = CEncyclopediaArticle::GetByIndex(int(i));
    const pcstr type = item->_xml->ReadAttrib(item->node, "article_type", "encyclopedia");
    for (int known = ARTICLE_DATA::eJournalArticle; pcstr name : {"journal", "task", "info"})
    {
        if (!xr_stricmp(type, name))
            return {of(item->id), known};
        ++known;
    }
    return {of(item->id), ARTICLE_DATA::eEncyclopediaArticle};
}

Dialog dialog(size_t i)
{
    const ITEM_DATA* item = CPhraseDialog::GetByIndex(int(i));
    if (!item->_xml->NavigateToNode(item->node, "phrase_list", 0))
    {
        CDialogScriptHelper helper;
        helper.Load(item->_xml, item->node);
        return {of(item->id), of(item->_xml->Read(item->node, "caption", 0, nullptr)),
            of(item->_xml->Read(item->node, "init_func", 0, "")), item->_xml->ReadAttribInt(item->node, "priority", 0),
            ScriptProbe::of_helper(helper)};
    }
    DialogProbe one;
    one.Load(item->id);
    const SPhraseDialogData& all = one.all();
    Dialog result{of(item->id), of(all.m_sCaption), "", all.m_iPriority, ScriptProbe::of_helper(all.m_ScriptDialogHelper)};
    for (const auto& [id, vertex] : all.m_PhraseGraph.vertices())
    {
        CPhrase& phrase = *vertex->data();
        Phrase& told = result.phrases.emplace_back();
        told = {of(id), of(phrase.GetText()), PhraseProbe::script(phrase), phrase.GoodwillLevel(), phrase.IsFinalizer(),
            ScriptProbe::of_helper(*phrase.GetScriptHelper())};
        for (const auto& edge : vertex->edges())
            told.next.push_back(of(edge.vertex_id()));
    }
    std::ranges::sort(result.phrases, {}, &Phrase::id);
    return result;
}

Profile profile(size_t i)
{
    ProfileProbe one;
    one.Load(CCharacterInfo::IndexToId(int(i)));
    const SCharacterProfile& all = one.all();
    if (all.m_CharacterId.size())
        return {of(one.Profile()), of(all.m_CharacterId)};
    return {of(one.Profile()), "", of(all.m_Class), all.m_Rank, all.m_Reputation};
}

Character character(size_t i)
{
    const shared_str id = CSpecificCharacter::IndexToId(int(i));
    CharacterProbe one;
    one.Load(id);
    const SSpecificCharacterData& all = one.all();
    Character c;
    c.id = of(id);
    c.name = of(one.Name());
    c.bio = of(one.Bio());
    c.supplies = of(one.SupplySpawn());
    c.voice = of(one.sound_voice_prefix());
    c.wounds = of(one.critical_wound_weights());
    c.terrain = of(one.terrain_sect());
    c.visual = of(one.Visual());
    c.start = of(all.m_StartDialog);
    c.icon = of(one.IconName());
    c.community = of(one.Community().id());
    c.dialogs = of(all.m_ActorDialogs);
    c.kind = all.m_Classes.empty() ? "" : of(all.m_Classes.front());
    c.panic = one.panic_threshold();
    c.hit = one.hit_probability_factor();
    c.crouch = one.crouch_type();
    c.rank = one.Rank();
    c.reputation = one.Reputation();
    c.mechanic = one.upgrade_mechanic();
    c.barter = one.barter_mode();
    c.no_random = all.m_bNoRandom;
    c.team_default = all.m_bDefaultForCommunity;
    c.endless = one.MoneyDef().inf_money;
    c.min_money = one.MoneyDef().min_money;
    c.max_money = one.MoneyDef().max_money;
    return c;
}
#endif

std::string listed(const Strings& list)
{
    std::string all;
    for (const std::string& one : list)
        all += (all.empty() ? "" : ", ") + one;
    return "{" + all + "}";
}

std::string said(const Script& script)
{
    return std::format("when {} do {} has {} lacks {} gives {} takes {}", listed(script.preconditions), listed(script.actions),
        listed(script.has), listed(script.lacks), listed(script.gives), listed(script.takes));
}

std::string said(const Info& info)
{
    return std::format("{}: takes {} articles {} hides {} tasks {} dialogs {}; {}", info.id, listed(info.takes),
        listed(info.articles), listed(info.hides), listed(info.tasks), listed(info.dialogs), said(info.script));
}

std::string said(const Profile& profile)
{
    return profile.character.empty() ?
        std::format("{}: any of [{}] rank {} reputation {}", profile.id, profile.kind, profile.rank, profile.reputation) :
        std::format("{}: {}", profile.id, profile.character);
}

std::string said(const Character& one)
{
    return std::format("{}: [{}] [{}] of {} rank {} reputation {} kind [{}] no random {} team default {}; visual {} icon {} "
                       "voice {} terrain {} wounds {} panic {} hit {} crouch {} mechanic {} barter {}; money {}..{} endless {}; "
                       "starts {} dialogs {}; supplies [{}]",
        one.id, one.name, one.bio, one.community, one.rank, one.reputation, one.kind, one.no_random, one.team_default, one.visual,
        one.icon, one.voice, one.terrain, one.wounds, one.panic, one.hit, one.crouch, one.mechanic, one.barter, one.min_money,
        one.max_money, one.endless, one.start, listed(one.dialogs), one.supplies);
}

std::string said(const Dialog& dialog)
{
    std::string all = std::format("{}: [{}] priority {} built by [{}]; {}", dialog.id, dialog.caption, dialog.priority,
        dialog.builder, said(dialog.script));
    for (const Phrase& phrase : dialog.phrases)
    {
        all += std::format("\n    {}: [{}] text of [{}] goodwill {} final {} next {}; {}", phrase.id, phrase.text,
            phrase.script_text, phrase.goodwill, phrase.final, listed(phrase.next), said(phrase.script));
    }
    return all;
}

std::string said(const Article& article) { return std::format("{}: {}", article.id, article.type); }

// A kind as text: its number, one entry of a hundred whole, and a sum of every twenty.
template <typename T>
std::string told(const char* kind, size_t count, T&& entry)
{
    std::string all = std::format("{}: {}\n", kind, count);
    std::uint64_t sum = 14695981039346656037ull;
    for (size_t i = 0; i < count; ++i)
    {
        std::string text = said(entry(i));
        for (const char c : text)
            sum = (sum ^ std::uint8_t(c)) * 1099511628211ull;
        for (char& c : text)
            if (c == '\r')
                c = ' ';
        if (i % 100 == 0)
            all += text + "\n";
        if (i % 20 == 19 || i + 1 == count)
            all += std::format("  up to {}: {:016x}\n", i, sum);
    }
    return all;
}
} // namespace

TEST(definitions, the_original_games_files_are_read_as_recorded)
{
    if (!mount())
        return;
    const tests::Stopwatch watch;
    read_all();
    const double read = watch.ms();
    std::string all = told("infos", infos(), info);
    all += told("articles", articles(), article);
    all += told("dialogs", dialogs(), dialog);
    all += told("profiles", profiles(), profile);
    all += told("characters", characters(), character);
    printf("    read in %.0f ms, told in %.0f ms\n", read, watch.ms() - read);
    tests::golden("definitions/original.txt", all);
}

#if __has_include("xrGame/base/definitions.h")
TEST(definitions, a_task_is_read_with_its_steps)
{
    start();
    read_tasks();
    CHECK(task_definitions().size() == 2, "%zu tasks", task_definitions().size());
    const TaskDefinition* task = task_definitions().find("find");
    CHECK(task && task->title == "find_title" && task->priority == 12 && task->icon == "find_icon", "the first of an id keeps it");
    CHECK(task && task->objectives.size() == 2);
    if (!task || task->objectives.size() != 2)
        return;

    const ObjectiveDefinition& itself = task->objectives[0];
    CHECK(itself.text == "find_text" && itself.article == "find_article" && itself.spot == "find_spot");
    CHECK(itself.spot_hint == "find_hint" && itself.spot_hidden && itself.story_object == "somebody");
    CHECK(of(itself.infos.complete) == (Strings{"found", "told"}) && of(itself.infos.fail) == Strings{"lost"});
    CHECK(of(itself.infos.on_complete) == Strings{"known"} && of(itself.infos.on_fail) == Strings{"forgotten"});
    CHECK(of(itself.functions.complete) == Strings{"quest.is_found"} && of(itself.functions.fail) == Strings{"quest.is_lost"});
    CHECK(of(itself.functions.on_complete) == Strings{"quest.pay"} && of(itself.functions.on_fail) == Strings{"quest.blame"});

    const ObjectiveDefinition& step = task->objectives[1];
    CHECK(step.text == "step_text" && !step.spot.size() && !step.spot_hidden && step.infos.complete.empty());

    const TaskDefinition* bare = task_definitions().find("bare");
    CHECK(bare && !bare->title.size() && bare->priority == u32(-1) && bare->objectives.empty());
    CHECK(task_definitions().id_at(1) == "bare" && !task_definitions().id_at(2).size() && !task_definitions().id_at(-1).size());
    forget_tasks();
    CHECK(!task_definitions().size() && !task_definitions().find("find"));
}

TEST(definitions, a_dialog_is_read_with_its_phrases)
{
    start();
    tests::set_settings("[dialogs]\nfiles = small_dialogs\n");
    read_dialogs();
    CHECK(dialogs() == 2 && !find_dialog("without_a_beginning"), "%zu dialogs", dialogs());
    CHECK(dialog_definitions().find("made") && dialog_definitions().find("made")->builder == "quest.make");

    const auto talk = find_dialog("talk");
    CHECK(talk && talk->caption == "talk_caption" && talk->priority == 3 && talk->phrases.size() == 3);
    if (!talk || talk->phrases.size() != 3)
        return;
    CHECK(script_of(talk->script).has == Strings{"met"});
    const CPhrase* first = talk->phrases.find("0");
    const CPhrase* yes = talk->phrases.find("1");
    const CPhrase* asked = talk->phrases.find("2");
    CHECK(first && first->IsDummy() && first->goodwill == -10000 && !first->ends_talk);
    CHECK(yes && yes->text == "yes" && yes->goodwill == 50 && yes->ends_talk && !yes->IsDummy() && yes->next.empty());
    CHECK(asked && !asked->IsDummy() && asked->script_text == "quest.answer");
    CHECK(first && first->next.size() == 2 && first->next[0] == yes && first->next[1] == asked, "one that is not there is no answer");
    CHECK(asked && asked->next.size() == 1 && asked->next[0] == first, "a talk may come back");
    forget_dialogs();
}

namespace
{
// The scripts' engine with a function that makes dialogs and says how often it has.
struct DialogScripts
{
    DialogScripts()
    {
        GEnv.ScriptEngine = xr_new<CScriptEngine>();
        GEnv.ScriptEngine->init(&CDialogScriptHelper::script_register, false);
        lua_State* L = GEnv.ScriptEngine->lua();
        const bool loaded = luaL_dostring(L, "quest = { times = 0 }\n"
                                             "function quest.make(dialog)\n"
                                             "    quest.times = quest.times + 1\n"
                                             "    dialog:AddPhrase('made ' .. quest.times, '0', '', 0)\n"
                                             "end\n") == 0;
        CHECK(loaded, "%s", loaded ? "" : lua_tostring(L, -1));
    }
    ~DialogScripts() { xr_delete(GEnv.ScriptEngine); }
};

std::string first_text_of(const std::shared_ptr<const DialogDefinition>& dialog)
{
    const CPhrase* first = dialog ? dialog->phrases.find("0") : nullptr;
    return first ? of(first->text) : "no phrase";
}
} // namespace

// Of the files or virtual, a dialog that a function makes is made once and anew after the scripts have said so, and what
// its file says of it holds every time.
TEST(definitions, a_dialog_is_made_anew_when_the_scripts_say_so)
{
    start();
    tests::set_settings("[dialogs]\nfiles = small_dialogs\n");
    read_dialogs();
    {
        const DialogScripts scripts;
        const auto first = find_dialog("made");
        CHECK(first_text_of(first) == "made 1", "%s", first_text_of(first).c_str());
        CHECK(find_dialog("made") == first, "it is made once");

        CHECK(invalidate_dialog("made"));
        const auto second = find_dialog("made");
        CHECK(first_text_of(second) == "made 2", "%s", first_text_of(second).c_str());
        CHECK(second && second->phrases.size() == 1 && second->caption == "made_caption" && second->priority == 2);
        CHECK(second && script_of(second->script).has == Strings{"met"});
        CHECK(first_text_of(first) == "made 1", "whoever has the one before keeps it whole");

        CHECK(register_dialog("virtual", "quest.make") && first_text_of(find_dialog("virtual")) == "made 3");
        CHECK(invalidate_dialog("virtual") && first_text_of(find_dialog("virtual")) == "made 4");

        const auto talk = find_dialog("talk");
        CHECK(invalidate_dialog("talk") && find_dialog("talk") == talk, "its file has the phrases");
    }
    forget_dialogs();
}

TEST(definitions, a_function_adds_the_phrases_of_a_dialog)
{
    DialogDefinition dialog;
    CPhrase* first = dialog.AddPhrase("hello", "0", "", 0);
    CPhrase* second = dialog.AddPhrase("well", "1", "0", 10);
    CHECK(first && second && first->next.size() == 1 && first->next[0] == second && second->goodwill == 10);
    CHECK(!dialog.AddPhrase("hello", "0", "1", 0), "the dialog has it");
    CHECK(second && second->next.size() == 1 && second->next[0] == first, "and it follows another");
    CHECK(dialog.AddPhrase("alone", "2", "nowhere", 0) && dialog.phrases.size() == 3);
}
#endif
