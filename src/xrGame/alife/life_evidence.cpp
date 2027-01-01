// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/life_evidence.h"

#include "alife/alife_object_registry.h"
#include "alife/alife_online_offline_group_brain.h"
#include "alife/alife_simulator.h"
#include "alife/life_map.h"
#include "alife/xms_game.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "base/character_definitions.h"
#include "xrCore/LocatorAPI.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/Tuning.h"
#include "xrCore/xr_ini.h"

#include "xrLife/Names.h"

#include <cmath>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>

namespace LifeEvidence
{
namespace
{
namespace Bits = life::fact::Evidence;

constexpr u16 no_object = 0xffff;
Readers s_readers{};

// ---- texts ----------------------------------------------------------------------------------------------------------

std::string_view trimmed(const std::string_view text)
{
    constexpr std::string_view blank = " \t\r\n";
    const size_t first = text.find_first_not_of(blank);
    return first == std::string_view::npos ? std::string_view() :
                                             text.substr(first, text.find_last_not_of(blank) - first + 1);
}

template <typename Function>
void each_part(std::string_view list, const char between, const Function& run)
{
    while (!list.empty())
    {
        const size_t end = std::min(list.find(between), list.size());
        if (const std::string_view one = trimmed(list.substr(0, end)); !one.empty())
            run(one);
        list.remove_prefix(std::min(end + 1, list.size()));
    }
}

// What a condition list may answer, without the terms it stands under and without what it does.
xr_string without_terms(const std::string_view list)
{
    xr_string plain;
    char closes = '\0';
    for (const char letter : list)
    {
        if (closes)
        {
            if (letter == closes)
                closes = '\0';
        }
        else if (letter == '{')
            closes = '}';
        else if (letter == '%')
            closes = '%';
        else
            plain += letter;
    }
    return plain;
}

pcstr value(const CInifile& ini, const pcstr section, const pcstr line)
{
    if (!section || !ini.section_exist(section) || !ini.line_exist(section, line))
        return nullptr;
    const pcstr text = ini.r_string(section, line);
    return text && *text ? text : nullptr;
}

bool says_yes(const std::string_view text) { return CInifile::isBool(xr_lowered(trimmed(text)).c_str()); }

u32 sum_of(const shared_str& name) { return name.size() ? crc32(name.c_str(), u32(name.size())) : 0; }

// ---- whom the condition lists ask for -------------------------------------------------------------------------------

struct Word // that stands as an argument of a function in a condition list, in small letters
{
    xr_string name;
    xr_string mark;      // of the service whose job is for whoever has the name
    bool serves = false; // a job of a service is for him
};

struct Part // of a name no section has
{
    const Word* word = nullptr;
    bool of_a_kind = false; // many have it in theirs: it names a kind and nobody
};

struct Lists
{
    u32 mounted = 0;
    bool read = false;
    xr_vector<Word> words; // by name
    xr_vector<xr_string> squads; // story ids of squads somebody asks for, by name

    bool settled = false;
    xr_vector<xr_string> people; // sections squads are made of, by name
    xr_vector<xr_string> drawn;  // those of them who are drawn by lot, by name
    xr_vector<Part> parts;
};
Lists s_lists;

bool is_of_name(const char letter)
{
    return (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') || (letter >= '0' && letter <= '9') ||
        letter == '_';
}

// A job kept for a squad is a post of its garrison, unless what has happened to the player opens or closes it.
bool is_a_post(const std::string_view list, const size_t open)
{
    constexpr std::string_view names_a_squad = "target_squad_name";
    if (!list.substr(0, open).ends_with(names_a_squad))
        return false;
    const size_t from = list.rfind('{', open), to = list.find('}', open);
    if (from == std::string_view::npos || to == std::string_view::npos)
        return false;
    for (size_t i = from + 1; i + 1 < to; ++i)
        if ((list[i] == '+' || list[i] == '-') && !is_of_name(list[i - 1]) && is_of_name(list[i + 1]))
            return false;
    return true;
}

// configs\engine\life_evidence.ltx
struct Evidence
{
    u32 name_least, part_least, common, hardness;
    s64 several;

    void Read(const Tuning::Section& in)
    {
        in(name_least, "name_least");
        in(part_least, "part_least");
        in(several, "several");
        in(common, "common");
        in(hardness, "hardness", 0, 1000000);
    }
};
const Tuning::Table<Evidence> g_evidence{"engine_life_evidence"};

void take_names(const std::string_view list, xr_vector<Word>& words)
{
    for (size_t open = list.find('('); open != std::string_view::npos; open = list.find('(', open + 1))
    {
        const size_t end = list.find(')', open);
        if (end == std::string_view::npos)
            return;
        if (is_a_post(list, open))
            continue;
        each_part(list.substr(open + 1, end - open - 1), ':', [&](const std::string_view argument) {
            each_part(argument, ',', [&](const std::string_view name) {
                if (name.size() >= g_evidence->name_least &&
                    name.find_first_not_of("0123456789.-") != std::string_view::npos)
                    words.push_back({xr_lowered(name)});
            });
        });
    }
}

// The lines of births only bound a number, so whom they ask about nobody asks for.
constexpr std::string_view of_births[]{"spawn_num", "faction_respawn_num", "spawn_squads"};

void take_words(const std::string_view text, xr_vector<Word>& words)
{
    xr_vector<Word> suits; // whom the job of this section is for
    xr_string mark;
    bool serves = false;
    const auto end_section = [&] {
        for (Word& word : suits)
        {
            word.serves = serves;
            if (serves)
                word.mark = mark;
        }
        std::ranges::move(suits, std::back_inserter(words));
        suits.clear();
        mark.clear();
        serves = false;
    };

    each_part(text, '\n', [&](std::string_view line) {
        line = trimmed(line.substr(0, line.find(';')));
        if (line.starts_with('['))
        {
            end_section();
            return;
        }
        const size_t equals = line.find('=');
        if (equals == std::string_view::npos)
            return;
        const std::string_view key = trimmed(line.substr(0, equals)), said = trimmed(line.substr(equals + 1));
        if (key == "trade")
            serves |= !said.empty();
        else if (key == "level_spot")
        {
            const xr_string spot(trimmed(without_terms(said)));
            const std::string_view first = trimmed(std::string_view(spot).substr(0, spot.find(',')));
            if (!first.empty() && first != "nil")
            {
                serves = true;
                mark = xr_string(first);
            }
        }
        else if (said.find('(') != std::string_view::npos && said.find_first_of("{%") != std::string_view::npos &&
            std::ranges::find(of_births, key) == std::end(of_births))
            take_names(said, key == "suitable" ? suits : words);
    });
    end_section();
}

void sort_out(xr_vector<xr_string>& names)
{
    std::ranges::sort(names);
    const auto repeated = std::ranges::unique(names);
    names.erase(repeated.begin(), repeated.end());
}

// The story ids of squads: most of them only let a line of births see whether its squad is still there.
xr_vector<xr_string> ids_of_squads()
{
    xr_vector<xr_string> ids;
    for (const CInifile::Sect* const section : pSettings->sections())
        if (const pcstr name = section->Name.c_str(); value(*pSettings, name, "faction"))
            if (const pcstr id = value(*pSettings, name, "story_id"))
                ids.push_back(xr_lowered(trimmed(id)));
    sort_out(ids);
    return ids;
}

void take_ids_of_settings(const std::string_view text, const xr_vector<xr_string>& known, xr_vector<xr_string>& ids)
{
    each_part(text, '\n', [&](std::string_view line) {
        line = trimmed(line.substr(0, line.find(';')));
        const size_t equals = line.find('=');
        if (equals == std::string_view::npos || line.front() == '[')
            return;
        const std::string_view key = trimmed(line.substr(0, equals)), said = line.substr(equals + 1);
        if (key == "story_id" || std::ranges::find(of_births, key) != std::end(of_births))
            return;
        for (size_t from = 0; from < said.size();)
        {
            size_t to = from;
            while (to < said.size() && is_of_name(said[to]))
                ++to;
            if (to > from && !(from && said[from - 1] == '(' && is_a_post(said, from - 1)))
                if (const xr_string name = xr_lowered(said.substr(from, to - from));
                    std::ranges::binary_search(known, name))
                    ids.push_back(name);
            from = to + 1;
        }
    });
}

void take_ids_of_script(const std::string_view text, const xr_vector<xr_string>& known, xr_vector<xr_string>& ids)
{
    each_part(text, '\n', [&](std::string_view line) {
        line = line.substr(0, line.find("--"));
        for (size_t open = line.find_first_of("\"'"); open != std::string_view::npos;)
        {
            const size_t close = line.find(line[open], open + 1);
            if (close == std::string_view::npos)
                return;
            if (const xr_string name = xr_lowered(line.substr(open + 1, close - open - 1));
                std::ranges::binary_search(known, name))
                ids.push_back(name);
            open = line.find_first_of("\"'", close + 1);
        }
    });
}

template <typename Function>
void read_files(const pcstr root, const pcstr mask, const pcstr job, const Function& run)
{
    FS_FileSet files;
    FS.file_list(files, root, FS_ListFiles, mask);
    xr_vector<xr_string> names;
    names.reserve(files.size());
    for (const FS_File& file : files)
        names.push_back(file.name);
    using Found = decltype(run(std::string_view()));
    xr_vector<Found> found(names.size());
    TaskScheduler->ForEachIndex(job, names.size(), [&](const size_t i) {
        IReader* reader = FS.r_open(root, names[i].c_str());
        if (!reader)
            return;
        found[i] = run(std::string_view(static_cast<pcstr>(reader->pointer()), reader->length()));
        FS.r_close(reader);
    });
    for (auto& [words, squads] : found)
    {
        std::ranges::move(words, std::back_inserter(s_lists.words));
        std::ranges::move(squads, std::back_inserter(s_lists.squads));
    }
}

void read_words()
{
    struct Found
    {
        xr_vector<Word> words;
        xr_vector<xr_string> squads;
    };
    const xr_vector<xr_string> known = ids_of_squads();
    s_lists.words.clear();
    s_lists.squads.clear();
    read_files("$game_config$", "*.ltx,*.ltxp", "life.lists", [&known](const std::string_view text) {
        Found found;
        if (text.find('(') != std::string_view::npos)
            take_words(text, found.words);
        take_ids_of_settings(text, known, found.squads);
        return found;
    });
    read_files("$game_scripts$", "*.script", "life.scripts", [&known](const std::string_view text) {
        Found found;
        take_ids_of_script(text, known, found.squads);
        return found;
    });
    sort_out(s_lists.squads);

    xr_vector<Word>& words = s_lists.words;
    std::ranges::stable_sort(words, {}, &Word::name);
    size_t kept = 0;
    for (size_t i = 0; i < words.size(); ++i)
    {
        if (!kept || words[kept - 1].name != words[i].name)
        {
            if (kept != i)
                words[kept] = std::move(words[i]);
            ++kept;
            continue;
        }
        Word& same = words[kept - 1];
        same.serves |= words[i].serves;
        if (same.mark.empty())
            same.mark = std::move(words[i].mark);
    }
    words.resize(kept);
}

const Word* word_of(const std::string_view name)
{
    const u32 mounted = FS.configs_mounted();
    if (!s_lists.read || s_lists.mounted != mounted)
    {
        read_words();
        s_lists.read = true;
        s_lists.mounted = mounted;
        s_lists.settled = false;
    }
    const auto word = std::ranges::lower_bound(
        s_lists.words, name, {}, [](const Word& one) { return std::string_view(one.name); });
    return word != s_lists.words.end() && word->name == name ? &*word : nullptr;
}

// What the settings and the map add to the words: who is drawn by lot, and which words name nothing by themselves.
void settle_lists(const life::Map& map)
{
    static_cast<void>(word_of({}));
    if (s_lists.settled)
        return;
    s_lists.settled = true;
    s_lists.people.clear();
    s_lists.drawn.clear();
    s_lists.parts.clear();

    const CInifile& settings = *pSettings;
    for (const CInifile::Sect* const section : settings.sections())
    {
        const pcstr name = section->Name.c_str();
        if (!value(settings, name, "faction"))
            continue;
        for (const pcstr line : {"npc", "npc_random"})
        {
            const pcstr members = value(settings, name, line);
            if (!members)
                continue;
            const bool by_lot = line[3] != '\0';
            each_part(members, ',', [&](const std::string_view member) {
                s_lists.people.push_back(xr_lowered(member));
                if (by_lot)
                    s_lists.drawn.push_back(s_lists.people.back());
            });
        }
    }
    sort_out(s_lists.people);
    sort_out(s_lists.drawn);

    for (const Word& word : s_lists.words)
        if (word.name.size() >= g_evidence->part_least && word.name.find('_') != xr_string::npos &&
            !settings.section_exist(word.name.c_str()) && map.place_named(word.name.c_str()) == life::none)
        {
            const s64 fit = std::ranges::count_if(s_lists.people,
                [&](const xr_string& section) { return section.find(word.name) != xr_string::npos; });
            s_lists.parts.push_back({&word, fit > g_evidence->several});
        }
}

struct Asked // of a person's section
{
    bool told = false, serves = false;
    xr_string mark;

    void add(const Word& word)
    {
        told = true;
        serves |= word.serves;
        if (mark.empty())
            mark = word.mark;
    }
};
xr_flat_hash_map<shared_str, Asked> s_asked;

const Asked& asked_for(const life::Map& map, const shared_str& section)
{
    settle_lists(map);
    const auto [row, is_new] = s_asked.try_emplace(section);
    Asked& asked = row->second;
    if (!is_new)
        return asked;
    const xr_string name = xr_lowered(section.c_str());
    if (std::ranges::binary_search(s_lists.drawn, name))
        return asked; // one of many who have it
    if (const Word* const word = word_of(name))
        asked.add(*word);
    for (const Part& part : s_lists.parts)
        if (!part.of_a_kind && name.find(part.word->name) != xr_string::npos)
            asked.add(*part.word);
    return asked;
}

// A list or a script asks for the squad by its section or its story id, or it does something by its death. (A pack
// with a story id was put where it is for a reason and is asked for by that alone.)
bool is_asked_for(const life::Map& map, const shared_str& squad, const bool pack)
{
    settle_lists(map);
    const CInifile& settings = *pSettings;
    const pcstr section = squad.c_str();
    const pcstr id = value(settings, section, "story_id");
    return (id && (pack || std::ranges::binary_search(s_lists.squads, xr_lowered(trimmed(id))))) ||
        value(settings, section, "on_death") ||
        (!value(settings, section, "npc_random") && word_of(xr_lowered(section)));
}

// ---- rows -----------------------------------------------------------------------------------------------------------

struct Of // whatever has been asked of the rows
{
    xr_flat_hash_map<shared_str, u8> communities, families, kinds, hardness;
    xr_flat_hash_map<shared_str, Brings> squads;
    xr_flat_hash_map<shared_str, bool> radios;
};
Of s_of;

template <typename Row, typename Function>
Row remembered(xr_flat_hash_map<shared_str, Row>& rows, const shared_str& name, const Function& read)
{
    if (const auto known = rows.find(name); known != rows.end())
        return known->second;
    const Row row = read();
    rows.emplace(name, row);
    return row;
}

// Of a beast's section, 0 weak to 2 strong.
u32 grade_of(const pcstr section)
{
    const pcstr said = value(*pSettings, section, "spec_rank");
    const std::string_view grade = said ? trimmed(said) : std::string_view();
    return grade == "weak" ? 0 : grade == "strong" ? 2 : 1;
}

template <typename Function>
void each_member(const pcstr squad, const Function& run)
{
    for (const pcstr line : {"npc", "npc_random"})
        if (const pcstr members = value(*pSettings, squad, line))
            each_part(members, ',', run);
}

// ---- the character --------------------------------------------------------------------------------------------------

struct Characters
{
    bool read = false;
    xr_flat_hash_map<shared_str, std::pair<s64, u32>> ranks; // by class: their sum and how many
    xr_flat_hash_map<shared_str, u32> topics;                // how many have a topic for the player
};
Characters s_characters;

const Characters& characters()
{
    if (s_characters.read)
        return s_characters;
    s_characters.read = true;
    for (const CharacterDefinition& character : character_definitions())
    {
        auto& [sum, count] = s_characters.ranks[character.kind];
        sum += character.rank;
        ++count;
        for (const shared_str& topic : character.actor_dialogs)
            ++s_characters.topics[topic];
    }
    return s_characters;
}

// The rank of whoever is made of the section: his character's, his profile's, or the mean of his class.
int rank_of_section(const pcstr section)
{
    const pcstr id = value(*pSettings, section, "character_profile");
    const ProfileDefinition* const profile = id ? profile_definitions().find(id) : nullptr;
    if (!profile)
        return 0;
    if (profile->character.size())
        return character_of(profile->character).rank;
    if (profile->rank != NO_RANK)
        return profile->rank;
    const auto of_class = characters().ranks.find(profile->kind);
    return of_class != s_characters.ranks.end() ? int(of_class->second.first / of_class->second.second) : 0;
}

// Named by his profile, with something to talk about that hardly anybody else has.
bool has_a_word_of_his_own(const CharacterDefinition& character, const shared_str& profile)
{
    const ProfileDefinition* const asked = profile_definitions().find(profile);
    if (!asked || asked->character != character.id)
        return false;
    const auto& topics = characters().topics;
    return std::ranges::any_of(character.actor_dialogs, [&](const shared_str& topic) {
        const auto had = topics.find(topic);
        return had != topics.end() && had->second <= g_evidence->common;
    });
}

bool is_radio(const shared_str& thing)
{
    return remembered(s_of.radios, thing, [&] { return s_readers.radio(*pSettings, thing.c_str()); });
}

// He has one, comes with one, or his section says that he can take one in his hand.
bool has_radio(const CSE_ALifeHumanAbstract& person, const CharacterDefinition& character)
{
    for (const ALife::_OBJECT_ID id : person.children)
        if (const CSE_ALifeDynamicObject* const thing = ai().alife().objects().object(id, true);
            thing && is_radio(thing->s_name))
            return true;

    bool found = false;
    each_part(character.supplies, '\n', [&](const std::string_view line) {
        if (!line.starts_with('[') && !line.starts_with('#'))
            found |= is_radio(shared_str(xr_string(trimmed(line.substr(0, line.find_first_of("=,;")))).c_str()));
    });
    if (const pcstr held = value(*pSettings, person.s_name.c_str(), "attachable_items"); held && !found)
        each_part(held, ',', [&](const std::string_view thing) {
            found = found || is_radio(shared_str(xr_string(thing).c_str()));
        });
    return found;
}

// ---- what somebody's own logic says ---------------------------------------------------------------------------------

struct Own
{
    xr_string mark;
    bool serves = false;
};
xr_map<xr_string, Own> s_logic; // of the files the objects name

Own read_logic(const CInifile& ini)
{
    Own own;
    own.serves = value(ini, "logic", "trade");
    if (const pcstr spot = value(ini, "logic", "level_spot"))
    {
        const xr_string plain = without_terms(spot);
        const std::string_view first = trimmed(std::string_view(plain).substr(0, plain.find(',')));
        if (!first.empty() && first != "nil")
        {
            own.mark = xr_string(first);
            own.serves = true;
        }
    }
    return own;
}

Own logic_of(const CInifile& ini)
{
    const pcstr file = value(ini, "logic", "cfg");
    if (!file)
        return read_logic(ini);
    const auto [row, is_new] = s_logic.try_emplace(file);
    string_path path;
    if (is_new && FS.exist(path, "$game_config$", file))
        row->second = read_logic(CInifile(path, true, true, false));
    return row->second;
}

bool is_in_a_story(const CInifile& ini) { return ini.section_exist("story_object") && ini.line_count("story_object"); }

// The keys of the life an author wrote: of the object, of his section, of his squad's.
struct Words
{
    const CInifile* own = nullptr;
    pcstr section = nullptr, squad = nullptr;

    [[nodiscard]] pcstr operator()(const pcstr key) const
    {
        for (const pcstr place : {"life", "logic"})
            if (const pcstr said = own ? value(*own, place, key) : nullptr)
                return said;
        if (const pcstr said = value(*pSettings, section, key))
            return said;
        return squad ? value(*pSettings, squad, key) : nullptr;
    }
};

u16 freedom_said(const pcstr text)
{
    if (!text)
        return 0;
    const std::string_view word = trimmed(text);
    if (word == "fixed")
        return Bits::SaysFixed;
    if (word == "tethered")
        return Bits::SaysTethered;
    if (word == "household")
        return Bits::SaysHousehold;
    if (word == "free")
        return Bits::SaysFree;
    Msg("! [LIFE] life_class = %s: it is fixed, tethered, household or free", text);
    return 0;
}

// "courage 40, greed -20"; the settings give it without the spaces.
void read_traits(const pcstr text, life::fact::PersonHere& here)
{
    each_part(text, ',', [&](const std::string_view one) {
        const size_t gap = one.find_first_of(" \t:+-0123456789");
        const u8 trait = life::names::find(life::names::traits, one.substr(0, gap));
        if (trait == life::none8 || gap == std::string_view::npos)
        {
            Msg("! [LIFE] life_traits = %s: there is no such trait, or it has no number", text);
            return;
        }
        const xr_string number(trimmed(one.substr(one[gap] == ':' ? gap + 1 : gap)));
        here.traits[trait] = s8(std::clamp(std::atoi(number.c_str()), -100, 100));
        here.said_traits = u8(here.said_traits | 1 << trait);
    });
}

u8 calling_named(const life::Rules& rules, const std::string_view name)
{
    const auto row = std::ranges::find_if(
        rules.callings, [name](const life::Calling& calling) { return std::string_view(calling.name) == name; });
    return row != rules.callings.end() ? u8(row - rules.callings.begin()) : life::none8;
}

// ---- terrains -------------------------------------------------------------------------------------------------------

struct Terrain // what its own settings and those of its file say, read once
{
    u8 room = 0;
    xr_vector<shared_str> births;
    xr_string kinds, neutral, sources, can_fall, region; // of the life, as they are written; empty where nothing is
};
xr_map<u16, Terrain> s_terrains;

struct Beasts
{
    bool read = false;
    xr_vector<shared_str> names;
};
Beasts s_beasts;

// Its own words, then those of the file it names.
struct Written
{
    const CInifile& own;
    std::optional<CInifile> file;

    explicit Written(CSE_ALifeSmartZone& terrain) : own(terrain.spawn_ini())
    {
        const pcstr name = value(own, "smart_terrain", "cfg");
        string_path path;
        if (name && FS.exist(path, "$game_config$", name))
            file.emplace(path, true, true, false);
    }

    [[nodiscard]] pcstr operator()(const pcstr key) const
    {
        const pcstr said = value(own, "smart_terrain", key);
        return said || !file ? said : value(*file, "smart_terrain", key);
    }

    [[nodiscard]] const CInifile* with(const pcstr section) const
    {
        if (own.section_exist(section))
            return &own;
        return file && file->section_exist(section) ? &*file : nullptr;
    }
};

// Of a number that a condition list may choose: the most it can be.
u8 most_of(const pcstr list)
{
    int most = 0;
    if (list)
        each_part(without_terms(list), ',', [&](const std::string_view number) {
            most = std::max(most, std::atoi(xr_string(number).c_str()));
        });
    return u8(std::min(most, 0xff));
}

void read_births(const Written& written, xr_vector<shared_str>& births)
{
    const pcstr rows = written("respawn_params");
    const CInifile* const ini = rows ? written.with(rows) : nullptr;
    if (!ini)
        return;
    for (const CInifile::Item& row : ini->r_section(rows).Data)
    {
        const CInifile* const holder = row.first.size() ? written.with(row.first.c_str()) : nullptr;
        const pcstr squads = holder ? value(*holder, row.first.c_str(), "spawn_squads") : nullptr;
        if (squads)
            each_part(without_terms(squads), ',', [&](const std::string_view squad) {
                births.emplace_back(xr_string(squad).c_str());
            });
    }
}

const Terrain& terrain_of(CSE_ALifeSmartZone& object)
{
    const auto [row, is_new] = s_terrains.try_emplace(object.ID);
    Terrain& terrain = row->second;
    if (!is_new)
        return terrain;
    const Written written(object);
    const auto text = [&written](const pcstr key) {
        const pcstr said = written(key);
        return said ? xr_string(trimmed(said)) : xr_string();
    };
    terrain.room = most_of(written("max_population"));
    terrain.kinds = text("life_kind");
    terrain.neutral = text("life_neutral");
    terrain.sources = text("life_source");
    terrain.can_fall = text("life_can_fall");
    terrain.region = text("life_region");
    read_births(written, terrain.births);
    return terrain;
}

u16 kinds_said(const xr_string& words, const life::Place& place)
{
    u16 kinds = 0;
    each_part(words, ',', [&](const std::string_view word) {
        const u8 kind = life::names::find(life::names::places, word);
        if (kind == life::none8)
            Msg("! [LIFE] %s: life_kind = %s: there is no such kind of place", place.name.c_str(), words.c_str());
        else
            kinds = u16(kinds | 1 << kind);
    });
    return kinds;
}

// Out of the seats: services make a base; fires and beds without them a camp.
u16 kinds_seen(const life::Place& place)
{
    using life::SeatKind;
    namespace Kinds = life::Kinds;
    const auto seats = [&](const SeatKind kind) { return u32(place.seats_of[u32(kind)]); };
    u32 kinds = 0;
    if (seats(SeatKind::Counter))
        kinds |= Kinds::Base;
    else if (seats(SeatKind::Bed) + seats(SeatKind::Fire))
        kinds |= Kinds::Camp;
    if (seats(SeatKind::Shelter))
        kinds |= Kinds::Shelter;
    if (seats(SeatKind::Field))
        kinds |= Kinds::Field;
    return u16(kinds);
}
} // namespace

void Learn(const Readers& readers) { s_readers = readers; }

void Forget()
{
    s_of = {};
    s_asked.clear();
    s_logic.clear();
    s_characters = {};
    s_terrains.clear();
    s_beasts = {};
    s_lists.settled = false;
}

// ---- rows -----------------------------------------------------------------------------------------------------------

u8 Community(const life::Rules& rules, const shared_str name)
{
    return remembered(s_of.communities, name,
        [&] { return name.size() ? rules.community_named(name.c_str()) : life::none8; });
}

u8 Family(const life::Rules& rules, const shared_str section)
{
    return remembered(s_of.families, section,
        [&] { return section.size() ? s_readers.family(rules, *pSettings, section.c_str()) : life::none8; });
}

u8 SquadKind(const life::Rules& rules, const shared_str squad_section)
{
    return remembered(s_of.kinds, squad_section,
        [&] { return s_readers.squad_kind(rules, *pSettings, squad_section.c_str()); });
}

Brings SquadBrings(const life::Rules& rules, const shared_str squad_section)
{
    return remembered(s_of.squads, squad_section, [&] {
        const pcstr section = squad_section.c_str();
        Brings brings;
        brings.community = s_readers.community(rules, *pSettings, section);
        if (brings.community != life::none8)
            return brings;
        brings.family = Family(rules, squad_section);
        u32 count = 0, grades = 0;
        each_member(section, [&](const std::string_view member) {
            grades += grade_of(xr_string(member).c_str());
            ++count;
        });
        brings.strength = u8(count ? (grades + count / 2) / count : 1);
        return brings;
    });
}

u8 Hardness(const life::Rules& rules, const shared_str squad_section)
{
    return remembered(s_of.hardness, squad_section, [&] {
        if (SquadBrings(rules, squad_section).community == life::none8)
            return life::none8;
        u32 count = 0, steps = 0;
        each_member(squad_section.c_str(), [&](const std::string_view member) {
            const int rank = rank_of_section(xr_string(member).c_str());
            steps += rules.step_of(u32(std::max(rank, 0)));
            ++count;
        });
        return count ? u8(std::min(steps * g_evidence->hardness / count, 100u)) : life::none8;
    });
}

const xr_vector<shared_str>& NamesOfBeasts(const life::Rules& rules)
{
    if (s_beasts.read)
        return s_beasts.names;
    s_beasts.read = true;
    xr_flat_hash_map<shared_str, bool> seen;
    for (const CInifile::Sect* const section : std::as_const(*pSettings).sections())
    {
        const pcstr name = section->Name.c_str();
        const pcstr faction = value(*pSettings, name, "faction");
        if (!faction || !(value(*pSettings, name, "npc") || value(*pSettings, name, "npc_random")))
            continue;
        if (const shared_str known(faction); seen.try_emplace(known, true).second &&
            SquadBrings(rules, section->Name).family != life::none8)
            s_beasts.names.push_back(known);
    }
    return s_beasts.names;
}

// ---- people and squads ----------------------------------------------------------------------------------------------

life::fact::PersonHere Person(const life::Rules& rules, const life::Map& map, CSE_ALifeHumanAbstract& person)
{
    CSE_ALifeTraderAbstract& self = person;
    const CharacterDefinition& character = character_of(self.specific_character());
    const CSE_ALifeDynamicObject* const squad = person.m_group_id != no_object ?
        ai().alife().objects().object(person.m_group_id, true) :
        nullptr;
    const CInifile* const own_ini = person.m_ini_string.size() ? &person.spawn_ini() : nullptr;
    const Asked& asked = asked_for(map, person.s_name);
    const Own own = own_ini ? logic_of(*own_ini) : Own{};
    const Words said{own_ini, person.s_name.c_str(), squad ? squad->s_name.c_str() : nullptr};
    const xr_string& mark = own.mark.empty() ? asked.mark : own.mark;

    life::fact::PersonHere here;
    here.object = person.ID;
    here.squad = person.m_group_id;
    here.section = sum_of(person.s_name);
    const CHARACTER_COMMUNITY_INDEX community = self.Community();
    if (community >= 0 && size_t(community) < rules.communities.size())
        here.community = u8(community);
    here.rank = u16(std::clamp(self.Rank(), 0, 0xffff));
    here.reputation = s16(std::clamp(self.Reputation(), -0x7fff, 0x7fff));
    here.health = u8(std::clamp(int(std::ceil(person.get_health() * 100.f)), 1, 100));
    here.online = person.m_bOnline;
    here.purse = self.m_dwMoney;
    here.name = self.m_character_name;
    here.profile = self.character_profile().c_str() ? self.character_profile().c_str() : "";
    const float panic = fis_zero(character.panic_threshold) ?
        READ_IF_EXISTS(pSettings, r_float, person.s_name.c_str(), "panic_threshold", 0.f) :
        character.panic_threshold;
    here.panic = s8(std::clamp(int(std::lround(panic * 100.f)), -100, 100));

    if (const pcstr calling = said("life_calling"))
        here.calling = calling_named(rules, trimmed(calling));
    if (here.calling == life::none8)
        here.calling = s_readers.calling(
            rules, *pSettings, person.s_name.c_str(), mark.empty() ? nullptr : mark.c_str());
    if (const pcstr traits = said("life_traits"))
        read_traits(traits, here);
    if (const pcstr home = said("life_home"))
        here.home = map.place_named(xr_string(trimmed(home)).c_str());
    if (const pcstr successor = said("life_succession"))
        here.succession = xr_string(trimmed(successor));

    u32 evidence = freedom_said(said("life_class"));
    if (!dynamic_cast<const CSE_ALifeHumanStalker*>(&person))
        evidence |= Bits::Lame;
    if (own.serves || asked.serves || character.mechanic)
        evidence |= Bits::Serves;
    if (asked.told || person.m_story_id != INVALID_STORY_ID || (own_ini && is_in_a_story(*own_ini)) ||
        (squad && is_asked_for(map, squad->s_name, false)) ||
        has_a_word_of_his_own(character, self.character_profile()))
        evidence |= Bits::Told;
    if (here.calling < rules.callings.size() && rules.callings[here.calling].leads)
        evidence |= Bits::Leads;
    if (squad && value(*pSettings, squad->s_name.c_str(), "target_smart"))
        evidence |= Bits::Placed;
    if (has_radio(person, character))
        evidence |= Bits::Radio;
    if (squad)
        if (const u8 kind = SquadKind(rules, squad->s_name); kind < rules.squads.size() &&
            rules.squads[kind].guards_needed)
            evidence |= Bits::Science;

    // Whom nothing harms is somebody who matters.
    const pcstr may_die = said("life_may_die");
    const bool invulnerable = person.m_fpImmunityFactors.size() &&
        std::ranges::all_of(person.m_fpImmunityFactors, [](const float factor) { return fis_zero(factor); });
    if (may_die && says_yes(may_die))
        evidence |= Bits::MayDie;
    else if (may_die || invulnerable)
        evidence |= Bits::MayNotDie;
    here.evidence = u16(evidence);
    return here;
}

life::Index Garrison(const life::Rules& rules, const life::Map& map, const CSE_ALifeOnlineOfflineGroup& squad)
{
    const pcstr section = squad.s_name.c_str();
    const pcstr terrain = value(*pSettings, section, "target_smart");
    if (!terrain || value(*pSettings, section, "target_random_smart") || value(*pSettings, section, "invulnerability") ||
        SquadBrings(rules, squad.s_name).community == life::none8 || is_asked_for(map, squad.s_name, false) ||
        XmsSaves::ObjectOwner(squad.ID))
        return life::none;
    return map.place_named(xr_string(trimmed(terrain)).c_str()); // (a condition list is the name of no terrain)
}

life::fact::SquadHere Squad(const life::Rules& rules, const life::Map& map, CSE_ALifeOnlineOfflineGroup& squad)
{
    const Brings brings = SquadBrings(rules, squad.s_name);
    life::fact::SquadHere here;
    here.object = squad.ID;
    here.section = sum_of(squad.s_name);
    here.community = brings.community;
    here.family = brings.family;
    here.strength = brings.strength;
    here.kind = SquadKind(rules, squad.s_name);
    here.count = u8(std::min(squad.npc_count(), 0xffu));

    // Its people know whose they are and which terrain they were sent to.
    u16 terrain = no_object;
    for (const auto& [id, member] : squad.squad_members())
    {
        if (!CSE_Abstract::is_live_object(member))
            continue;
        if (terrain == no_object)
            terrain = member->m_smart_terrain_id;
        if (const auto* const person = smart_cast<const CSE_ALifeHumanAbstract*>(member))
        {
            const CHARACTER_COMMUNITY_INDEX community = person->Community();
            if (community >= 0 && size_t(community) < rules.communities.size())
                here.community = u8(community), here.family = life::none8;
            break;
        }
    }
    if (squad.m_tGraphID < map.vertices.size())
        here.vertex = squad.m_tGraphID;
    here.place = LifeMap::PlaceAt(map, here.vertex, squad.o_Position);
    if (const life::Index sent = terrain != no_object ? map.place_of(terrain) : life::none;
        sent != life::none && sent != here.place)
    {
        // (On the way past another one.)
        here.place = life::none;
        here.goal = sent;
    }
    if (const pcstr home = value(*pSettings, squad.s_name.c_str(), "life_home"))
        here.home = map.place_named(xr_string(trimmed(home)).c_str());
    else
        here.home = Garrison(rules, map, squad);

    u32 flags = 0;
    if (squad.m_bOnline)
        flags |= life::Flags::Online;
    if (squad.brain().led_by_script())
        flags |= life::Flags::Held;
    // Whoever a module has brought is that module's, whatever else is said of him.
    if (is_asked_for(map, squad.s_name, here.family != life::none8) || XmsSaves::ObjectOwner(squad.ID))
        flags |= life::Flags::Asked;
    if (value(*pSettings, squad.s_name.c_str(), "invulnerability"))
        flags |= life::Flags::Protected;
    here.flags = u16(flags);
    return here;
}

// ---- places ---------------------------------------------------------------------------------------------------------

u8 Room(CSE_ALifeSmartZone& terrain) { return terrain_of(terrain).room; }

void Place(const life::Rules& rules, const life::Map&, const CSE_ALifeSmartZone& terrain, life::Place& place)
{
    const Terrain& known = terrain_of(const_cast<CSE_ALifeSmartZone&>(terrain)); // (it reads its settings when asked)
    const pcstr name = place.name.c_str();

    u32 kinds = known.kinds.empty() ? kinds_seen(place) : kinds_said(known.kinds, place);
    if (known.kinds.empty() && std::ranges::any_of(known.births, [&](const shared_str& squad) {
            return SquadBrings(rules, squad).family != life::none8;
        }))
        kinds |= life::Kinds::Lair;
    if (known.neutral.empty() ? s_readers.neutral(*pSettings, name) : says_yes(known.neutral))
        kinds |= life::Kinds::Neutral;
    if (known.sources.empty())
        place.sources = s_readers.source(rules, *pSettings, name);
    else
        each_part(known.sources, ',', [&](const std::string_view community) {
            place.sources |= life::community_bit(rules.community_named(xr_string(community).c_str()));
        });
    if (place.sources)
        kinds |= life::Kinds::Source;

    place.kinds = u16(kinds);
    place.room = known.room;
    place.can_fall = known.can_fall.empty() ? !s_readers.never_falls(*pSettings, name) : says_yes(known.can_fall);
    place.told = terrain.m_story_id != INVALID_STORY_ID || word_of(xr_lowered(place.name));
}

xr_string Region(CSE_ALifeSmartZone& terrain, const pcstr level)
{
    const Terrain& known = terrain_of(terrain);
    return known.region.empty() ? s_readers.region(*pSettings, terrain.name_replace(), level) : known.region;
}

const xr_vector<shared_str>& BornAt(CSE_ALifeSmartZone& terrain) { return terrain_of(terrain).births; }
bool SaysItsKinds(CSE_ALifeSmartZone& terrain) { return !terrain_of(terrain).kinds.empty(); }
} // namespace LifeEvidence
