// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The reader of `*.storyasset` (docs/dead-air/STORIES.md) and of the words its lines are put together of.
#include "StdAfx.h"
#include "run/life_stories.h"

#include "xrCore/DiskFiles.h"
#include "xrCore/Text/CodePage.h"
#include "xrCore/Tuning.h"
#include "xrXms/xms_core.h"
#include "xrXms/xms_luadata.h"
#include "xrLocalization/StringTable.h"

#include "xrLife/Names.h"
#include "xrLocalization/Languages.h"

#include <bit>
#include <charconv>

namespace LifeStories
{
namespace
{
using namespace life;
using life::the_player; // (the game has a function of this name)
using XMS::LuaValue;

constexpr int version = 1;
constexpr pcstr extension = ".storyasset";

// configs\engine\life_stories.ltx
struct Unsaid
{
    Time caused_rest;
    u32 after_longer_by;

    void Read(const Tuning::Section& in)
    {
        in(caused_rest, "caused_rest", 0, 100'000);
        caused_rest *= hour;
        in(after_longer_by, "after_longer_by", 1);
    }
};
const Tuning::Table<Unsaid> g_unsaid{"engine_life_stories"};

// ---- the texts ------------------------------------------------------------------------------------------------------

using Languages = xr_vector<std::pair<xr_string, xr_vector<xr_string>>>; // UTF-8 or the page of the game, as written

template <size_t Count>
auto among(const pcstr (&all)[Count])
{
    return [&all](const std::string_view name) { return names::find(all, name); };
}

struct Role // somebody of the cast, by the name his file gives him
{
    xr_string name;
    u8 slot = 0;
};

struct Part // what the lines of a story are put together of
{
    xr_string name;
    Languages plain;
    xr_vector<std::pair<xr_string, Languages>> cases; // the faction of who writes, or what the doer shot with
};

struct Texts
{
    xr_map<xr_string, xr_vector<Role>, std::less<>> casts; // by the story
    xr_map<xr_string, xr_vector<Part>, std::less<>> parts; // by the story
    xr_map<xr_string, Languages, std::less<>> lines; // "<story>/<line>", every language with its variants
};
Texts s_texts;

constexpr std::string_view things[]{
    "player", "place", "beasts", "faction", "good", "thing", "money", "hours", "count"};
constexpr std::string_view arms[]{"pistol", "rifle", "sniper", "shotgun", "launcher", "grenade", "knife"};

// ---- the stories ----------------------------------------------------------------------------------------------------

bool is_text(const LuaValue& value) { return value.type == LuaValue::String; }
bool is_number(const LuaValue& value) { return value.type == LuaValue::Number; }
bool is_table(const LuaValue& value) { return value.type == LuaValue::Table; }
// The folder of a language is called by two or three letters; a word of the format in a wrong place is none.
bool is_language(const std::string_view key)
{
    constexpr std::string_view fields[]{"as", "to", "on", "no", "who"};
    if (std::ranges::contains(fields, key))
        return false;
    return (key.size() == 2 || key.size() == 3) && std::ranges::all_of(key, [](const char c) { return c >= 'a' && c <= 'z'; });
}

template <typename Row>
u8 row_named(const xr_vector<Row>& rows, const std::string_view name)
{
    const auto it = std::ranges::find(rows, name, [](const Row& row) { return std::string_view{row.name}; });
    return it == rows.end() ? none8 : u8(it - rows.begin());
}

// Reads one file. What is wrong first is what is said; the story is then left out whole.
class Reader
{
public:
    explicit Reader(const Rules& all) : rules(all) {}

    Story story;
    xr_vector<Remark> remarks;
    u8 steps = 0;
    struct Branch
    {
        const LuaValue* lines;
        xr_string label;
        size_t of; // of remarks: the line it goes on from
    };
    xr_vector<Branch> branches;
    xr_vector<Term> terms;
    xr_vector<Effect> effects;
    xr_vector<Stir> stirs;
    xr_vector<Voice> voices;
    xr_vector<std::pair<xr_string, Languages>> lines; // of each remark: its name in the story and its texts
    xr_vector<std::pair<xr_string, Languages>> manners; // the same of each voice
    xr_vector<Role> roles;
    xr_vector<Part> parts;
    xr_vector<std::pair<xr_string, Languages>> asides; // `face`, `thanks`
    xr_string event;
    xr_string error;

    bool read(const LuaValue& file, const xr_string& name);

private:
    const Rules& rules;
    xr_string where; // "lines[3]"

    template <typename... Parts>
    bool fail(const Parts&... parts)
    {
        if (!error.empty())
            return false;
        if (!where.empty())
            error = where + ": ";
        ((error += parts), ...);
        return false;
    }

    // ---- values
    bool truth(const xr_string& key, const LuaValue& value, bool& out)
    {
        if (value.type != LuaValue::Bool)
            return fail("'", key, "' is true or false");
        out = value.b;
        return true;
    }
    bool whole_number(const xr_string& key, const LuaValue& value, const s32 least, const s32 most, s32& out)
    {
        if (!is_number(value) || value.n < least || value.n > most)
            return fail("'", key, "' is a number from ", xr_string(std::to_string(least).c_str()), " to ",
                xr_string(std::to_string(most).c_str()));
        out = s32(value.n);
        return true;
    }
    // "2d", "1d12h", "30m".
    bool span(const xr_string& key, const LuaValue& value, Time& out)
    {
        const auto wrong = [&] { return fail("'", key, "' is a span of time such as \"30m\", \"6h\" or \"2d\""); };
        if (!is_text(value) || value.s.empty())
            return wrong();
        u64 sum = 0;
        const char* at = value.s.data();
        const char* const end = at + value.s.size();
        while (at != end)
        {
            u32 count = 0;
            const auto [after, bad] = std::from_chars(at, end, count);
            if (bad != std::errc{} || after == end)
                return wrong();
            const Time unit = *after == 'd' ? day
                : *after == 'h'             ? hour
                : *after == 'm'             ? minute
                : *after == 's'             ? 1
                                            : 0;
            if (!unit)
                return wrong();
            sum += u64(count) * unit;
            at = after + 1;
        }
        if (sum > 3650ull * day)
            return wrong();
        out = Time(sum);
        return true;
    }
    // A number is the least there must be; { from, to }; { min = , max = }.
    bool range(const xr_string& key, const LuaValue& value, const s32 scale, s32& least, s32& most)
    {
        const auto scaled = [&](const double n) { return s32(std::clamp(n * scale, -2e9, 2e9)); };
        if (is_number(value))
        {
            least = scaled(value.n);
            return true;
        }
        if (is_table(value) && value.arr.size() == 2 && is_number(value.arr[0]) && is_number(value.arr[1]))
        {
            least = scaled(value.arr[0].n);
            most = scaled(value.arr[1].n);
            return true;
        }
        if (is_table(value) && value.arr.empty() && !value.keys.empty())
        {
            for (size_t i = 0; i < value.keys.size(); ++i)
            {
                if (!is_number(value.vals[i]) || (value.keys[i] != "min" && value.keys[i] != "max"))
                    return fail("'", key, "' has min and max alone");
                (value.keys[i] == "min" ? least : most) = scaled(value.vals[i].n);
            }
            return true;
        }
        return fail("'", key, "' is a number, { from, to } or { min = , max = }");
    }
    // The same in time: "6h" is the most.
    bool spans(const xr_string& key, const LuaValue& value, s32& least, s32& most)
    {
        Time a = 0, b = 0;
        if (is_table(value) && value.arr.size() == 2)
        {
            if (!span(key, value.arr[0], a) || !span(key, value.arr[1], b))
                return false;
        }
        else if (!span(key, value, b))
            return false;
        least = s32(a);
        most = s32(b);
        return true;
    }
    template <typename Find>
    bool mask(const xr_string& key, const LuaValue& value, const Find& find, u64& out)
    {
        const auto one = [&](const LuaValue& name) {
            const u8 at = is_text(name) ? find(std::string_view{name.s}) : none8;
            if (at >= 64)
                return fail("'", key, "': there is no '", name.s, "'");
            out |= u64(1) << at;
            return true;
        };
        if (is_text(value))
            return one(value);
        if (!is_table(value) || value.arr.empty() || !value.keys.empty())
            return fail("'", key, "' is a name or a list of names");
        return std::ranges::all_of(value.arr, one);
    }
    template <typename Find>
    bool name(const xr_string& key, const LuaValue& value, const Find& find, u8& out)
    {
        out = is_text(value) ? find(std::string_view{value.s}) : none8;
        return out != none8 || fail("'", key, "': there is no '", value.s, "'");
    }
    bool role(const xr_string& key, const LuaValue& value, u8& out)
    {
        if (is_text(value))
            for (const Role& one : roles)
                if (one.name == value.s)
                {
                    out = one.slot;
                    return true;
                }
        return fail("'", key, "': nobody in `cast` is called '", value.s, "'");
    }

    // ---- conditions
    bool of_somebody(const LuaValue& table, u8 a, bool no);
    bool of_the_world(const xr_string& key, const LuaValue& value, bool& known);
    bool when(const LuaValue& table);
    bool counted(size_t first, u8& count)
    {
        if (terms.size() - first > 60)
            return fail("too many conditions");
        count = u8(terms.size() - first);
        return true;
    }

    // ---- lines
    bool deed(const LuaValue& value);
    bool stir(const LuaValue& value);
    bool line(const LuaValue& value, u8 step, const xr_string& label);
    bool voices_of(const LuaValue& value, const xr_string& label, Remark& remark);
    bool step_of(const LuaValue& value, u8 step, const xr_string& label);
    bool lines_from(const LuaValue& value, const xr_string& label);
    bool words(const xr_string& language, const LuaValue& value, Languages& to);
    bool all_words(const LuaValue& value, Languages& to);
    bool tokens(const xr_string& text);
    bool cast(const LuaValue& value);
    bool put_together(const LuaValue& value);
    bool head(const xr_string& key, const LuaValue& value);
};

struct Flagged
{
    std::string_view key;
    Ask what;
};
constexpr Flagged flagged[]{{"dead", Ask::Dead}, {"home", Ask::AtHome}, {"travels", Ask::Travels},
    {"leads", Ask::Leads}, {"wounded", Ask::Wounded}, {"war", Ask::War}, {"player", Ask::Player},
    {"player_near", Ask::PlayerNear}, {"hunted", Ask::Hunted}};

struct Ranged
{
    std::string_view key;
    Ask what;
    u8 row = 0;
};
constexpr Ranged ranged[]{{"courage", Ask::Trait, u8(Trait::Courage)}, {"greed", Ask::Trait, u8(Trait::Greed)},
    {"loyalty", Ask::Trait, u8(Trait::Loyalty)}, {"company", Ask::Trait, u8(Trait::Company)},
    {"diligence", Ask::Trait, u8(Trait::Diligence)}, {"purse", Ask::Purse}, {"days", Ask::DaysInZone},
    {"people", Ask::People}, {"knows_player", Ask::KnowsPlayer}};

bool Reader::of_somebody(const LuaValue& table, const u8 a, const bool no)
{
    if (!is_table(table) || !table.arr.empty())
        return fail("what is asked of somebody stands in { name = value }");
    for (size_t i = 0; i < table.keys.size(); ++i)
    {
        const xr_string& key = table.keys[i];
        const LuaValue& value = table.vals[i];
        Term term{.a = a, .b = a, .no = no};
        if (key == "later")
            continue; // cast() has seen it
        if (key == "no")
        {
            if (no)
                return fail("'no' within 'no'");
            if (!of_somebody(value, a, true))
                return false;
            continue;
        }
        if (const auto it = std::ranges::find(flagged, std::string_view{key}, &Flagged::key); it != std::end(flagged))
        {
            bool yes = true;
            if (!truth(key, value, yes))
                return false;
            term.what = it->what;
            term.no = no == yes;
        }
        else if (const auto row = std::ranges::find(ranged, std::string_view{key}, &Ranged::key);
            row != std::end(ranged))
        {
            term.what = row->what;
            term.row = row->row;
            const bool of_player = row->what == Ask::KnowsPlayer;
            if (of_player && value.type == LuaValue::Bool)
                term.no = no == value.b;
            else if (of_player && is_text(value))
            {
                if (!mask(key, value, among(names::ties), term.mask))
                    return false;
            }
            else if (!range(key, value, 1, term.least, term.most))
                return false;
        }
        else if (key == "rank")
        {
            term.what = Ask::Step;
            const auto find = among(names::steps);
            u8 from = 0, to = u8(Limits::steps - 1);
            if (is_table(value) && value.arr.size() == 2)
            {
                if (!name(key, value.arr[0], find, from) || !name(key, value.arr[1], find, to))
                    return false;
            }
            else if (name(key, value, find, from))
                to = from;
            else
                return false;
            term.least = from;
            term.most = to;
        }
        else if (key == "calling" || key == "faction" || key == "dream" || key == "place" || key == "part")
        {
            term.what = key == "calling" ? Ask::Calling
                : key == "faction"       ? Ask::Community
                : key == "dream"         ? Ask::Dream
                : key == "place"         ? Ask::Kind
                                         : Ask::Part;
            const auto find = [&](const std::string_view n) {
                switch (term.what)
                {
                case Ask::Calling: return row_named(rules.callings, n);
                case Ask::Community: return row_named(rules.communities, n);
                case Ask::Dream: return row_named(rules.dreams, n);
                case Ask::Kind: return names::find(names::places, n);
                default: return names::find(names::parts, n);
                }
            };
            if (!mask(key, value, find, term.mask))
                return false;
            if (term.what == Ask::Part && !story.on)
                return fail("'part' is asked only in a story `on` something that happened");
        }
        else if (key == "with" || key == "fellow")
        {
            term.what = key == "with" ? Ask::Together : Ask::SameCommunity;
            if (!role(key, value, term.b))
                return false;
        }
        else if (key == "tie" || key == "bond" || key == "within")
        {
            if (!is_table(value) || value.keys.empty())
                return fail("'", key, "' names whom it is about: { somebody = ... }");
            for (size_t k = 0; k < value.keys.size(); ++k)
            {
                Term one = term;
                LuaValue whom;
                whom.type = LuaValue::String;
                whom.s = value.keys[k];
                if (!role(key, whom, one.b))
                    return false;
                one.what = key == "tie" ? Ask::Tie : key == "bond" ? Ask::TieKind : Ask::Distance;
                const LuaValue& what = value.vals[k];
                const auto find = among(names::ties);
                if (key == "tie" ? !range(key, what, 1, one.least, one.most) :
                        key == "bond" ? !mask(key, what, find, one.mask) : !spans(key, what, one.least, one.most))
                    return false;
                terms.push_back(one);
            }
            continue;
        }
        else if (key == "needs" || key == "counts" || key == "has" || key == "after")
        {
            if (!is_table(value) || value.keys.empty())
                return fail("'", key, "' is written { name = value }");
            for (size_t k = 0; k < value.keys.size(); ++k)
            {
                Term one = term;
                const std::string_view what = value.keys[k];
                one.what = key == "needs" ? Ask::Need
                    : key == "counts"     ? Ask::Counted
                    : key == "has"        ? Ask::Carries
                                          : Ask::After;
                one.row = key == "needs" ? names::find(names::needs, what) :
                    key == "counts"      ? names::find(names::tallies, what) :
                    key == "has"         ? names::find(names::loads, what) :
                                           names::find(names::entries, what);
                if (one.row == none8 || (key == "after" && !one.row))
                    return fail("'", key, "': there is no '", value.keys[k], "'");
                if (key == "after")
                {
                    if (!spans(key, value.vals[k], one.least, one.most))
                        return false;
                }
                // (Of a hundred in the file, of a thousand in the life.)
                else if (!range(key, value.vals[k], key == "needs" ? 10 : 1, one.least, one.most))
                    return false;
                terms.push_back(one);
            }
            continue;
        }
        else if (key == "more")
        {
            term.what = Ask::More;
            const LuaValue* const count = is_table(value) ? value.get("count") : nullptr;
            const LuaValue* const than = is_table(value) ? value.get("than") : nullptr;
            if (!count || !than)
                return fail("'more' is written { count = \"beasts\", than = \"somebody\" }");
            if (!name(key, *count, among(names::tallies), term.row) ||
                !role(key, *than, term.b))
                return false;
        }
        else
            return fail("nothing is known of '", key, "' to ask of somebody");
        terms.push_back(term);
    }
    return true;
}

bool Reader::of_the_world(const xr_string& key, const LuaValue& value, bool& known)
{
    Term term;
    known = true;
    if (key == "hour")
    {
        term.what = Ask::Hour;
        if (!is_table(value) || value.arr.size() != 2)
            return fail("'hour' is { from, to }, over midnight too");
        s32 from = 0, to = 0;
        if (!whole_number(key, value.arr[0], 0, 24, from) || !whole_number(key, value.arr[1], 0, 24, to))
            return false;
        term.least = from;
        term.most = to;
    }
    else if (key == "after_emission")
    {
        term.what = Ask::AfterEmission;
        if (!spans(key, value, term.least, term.most))
            return false;
    }
    else if (key == "ago")
    {
        term.what = Ask::Ago;
        if (!story.on)
            return fail("'ago' is asked only of something that happened");
        if (!spans(key, value, term.least, term.most))
            return false;
    }
    else if (key == "age" || key == "amount")
    {
        term.what = key == "age" ? Ask::Age : Ask::Amount;
        if (!range(key, value, 1, term.least, term.most))
            return false;
        if (term.what == Ask::Amount && !story.on && event.empty())
            return fail("'amount' is asked only of something that happened");
    }
    else if (key == "chance")
    {
        term.what = Ask::Chance;
        s32 percent = 0;
        if (!whole_number(key, value, 1, 100, percent))
            return false;
        term.least = percent * 10;
    }
    else if (key == "by")
    {
        term.what = Ask::By;
        if (!story.on && event.empty() && story.call != CallKind::Attacked)
            return fail("'by' is asked only of something that happened and of who attacks");
        if (!mask(key, value, among(names::causes), term.mask))
            return false;
    }
    else if (key == "foes")
    {
        term.what = Ask::Foes;
        if (story.call != CallKind::Attacked)
            return fail("'foes' is asked only when somebody is attacked");
        if (!range(key, value, 1, term.least, term.most))
            return false;
    }
    else if (key == "why")
    {
        term.what = Ask::Motive;
        if (!mask(key, value, among(names::motives), term.mask))
            return false;
    }
    else
    {
        known = false;
        return true;
    }
    terms.push_back(term);
    return true;
}

// Of the hour and the world, and of anybody of the cast by his name.
bool Reader::when(const LuaValue& table)
{
    if (!is_table(table) || !table.arr.empty())
        return fail("'when' is written { condition = value, somebody = { ... } }");
    for (size_t i = 0; i < table.keys.size(); ++i)
    {
        bool known = false;
        if (!of_the_world(table.keys[i], table.vals[i], known))
            return false;
        if (known)
            continue;
        const auto one = std::ranges::find(roles, table.keys[i], &Role::name);
        if (one == roles.end())
            return fail("'when': neither a condition nor somebody of the cast is called '", table.keys[i], "'");
        if (!of_somebody(table.vals[i], one->slot, false))
            return false;
    }
    return true;
}

// { "tie", "asker", "friend", -20 }
bool Reader::deed(const LuaValue& value)
{
    if (!is_table(value) || value.arr.empty() || !is_text(value.arr[0]) || !value.keys.empty())
        return fail("what a line does is written { \"tie\", \"somebody\", \"another\", 10 }");
    const xr_string& what = value.arr[0].s;
    const auto part = [&](const size_t at) -> const LuaValue& {
        static const LuaValue nothing;
        return at < value.arr.size() ? value.arr[at] : nothing;
    };
    const auto many = [&](const size_t count) {
        return value.arr.size() == count + 1 ||
            fail("'", what, "' takes ", xr_string(std::to_string(count).c_str()), " values");
    };
    Effect effect;
    const auto two = [&] { return role(what, part(1), effect.a) && role(what, part(2), effect.b); };
    if (what == "tie")
    {
        effect.what = Deed::Tie;
        if (!many(3) || !two() || !whole_number(what, part(3), -100, 100, effect.amount))
            return false;
    }
    else if (what == "bond")
    {
        effect.what = Deed::Kind;
        if (!many(3) || !two() ||
            !name(what, part(3), among(names::ties), effect.row))
            return false;
    }
    else if (what == "pay")
    {
        effect.what = Deed::Pay;
        if (!many(3) || !two() || !whole_number(what, part(3), 1, 1000000, effect.amount))
            return false;
    }
    else if (what == "give")
    {
        effect.what = Deed::Loads;
        if (!many(4) || !two() ||
            !name(
                what, part(3), among(names::loads), effect.row) ||
            !whole_number(what, part(4), 1, 1000, effect.amount))
            return false;
    }
    else if (what == "visit" || what == "pursue" || what == "join")
    {
        effect.what = what == "visit" ? Deed::Visit : what == "pursue" ? Deed::Pursue : Deed::Join;
        if (!many(2) || !two())
            return false;
    }
    else if (what == "leave")
    {
        effect.what = Deed::Quit;
        if (!many(1) || !role(what, part(1), effect.a))
            return false;
    }
    else if (what == "mark")
    {
        effect.what = Deed::Mark;
        if (!many(1) ||
            !name(what, part(1), among(names::tallies), effect.row))
            return false;
    }
    else if (what == "dream")
    {
        effect.what = Deed::Dream;
        if (!many(2) || !role(what, part(1), effect.a) ||
            !name(what, part(2), [&](const std::string_view n) { return row_named(rules.dreams, n); }, effect.row))
            return false;
    }
    else if (what == "remember")
    {
        effect.what = Deed::Remember;
        if (!many(3) ||
            !name(
                what, part(1), among(names::entries), effect.row) ||
            !role(what, part(2), effect.a) || !role(what, part(3), effect.b))
            return false;
        // (Entries the life itself draws conclusions from are not for a file to make up.)
        constexpr EntryKind told[]{EntryKind::Evening, EntryKind::Helped, EntryKind::Answered, EntryKind::Cheated,
            EntryKind::Dealt, EntryKind::Threat};
        if (!std::ranges::contains(told, EntryKind(effect.row)))
            return fail("'remember' takes evening, helped, answered, cheated, dealt or threat");
    }
    else
        return fail("no line can do '", what, "'");
    effects.push_back(effect);
    return true;
}

// { "search", chance = 20, most = 2, reach = "6h", when = { reader = { ... }, writer = { ... } } }
bool Reader::stir(const LuaValue& value)
{
    if (!is_table(value) || value.arr.size() != 1 || !is_text(value.arr[0]))
        return fail("what readers may do is written { \"search\", chance = 20 }");
    Stir row;
    u8 what = 0;
    if (!name("stirs", value.arr[0], among(names::moves), what))
        return false;
    row.what = Move(what);
    row.first_term = u16(terms.size());
    for (size_t i = 0; i < value.keys.size(); ++i)
    {
        const xr_string& key = value.keys[i];
        const LuaValue& field = value.vals[i];
        s32 number = 0;
        if (key == "chance")
        {
            if (!whole_number(key, field, 1, 100, number))
                return false;
            row.chance = number * 10;
        }
        else if (key == "most")
        {
            if (!whole_number(key, field, 1, 8, number))
                return false;
            row.most = u8(number);
        }
        else if (key == "reach")
        {
            if (!span(key, field, row.reach))
                return false;
        }
        else if (key == "when")
        {
            // Two people of its own: who wrote and who reads.
            xr_vector<Role> of_story{{"writer", 0}, {"reader", 1}};
            std::swap(roles, of_story);
            const bool good = when(field);
            std::swap(roles, of_story);
            if (!good)
                return false;
        }
        else
            return fail("a stir has no '", key, "'");
    }
    if (row.what == Move::Pursue && !story.on)
        return fail("'pursue' needs somebody the story is `on`");
    if (!counted(row.first_term, row.terms))
        return false;
    stirs.push_back(row);
    return true;
}

// Every `$word` of a text is somebody of the cast, something the matter has or a part of the story.
bool Reader::tokens(const xr_string& text)
{
    const std::string_view all = text;
    for (size_t at = all.find('$'); at != std::string_view::npos; at = all.find('$', at + 1))
    {
        size_t end = at + 1;
        while (end < all.size() && (std::isalnum(u8(all[end])) || all[end] == '_') && u8(all[end]) < 0x80)
            ++end;
        const std::string_view word = all.substr(at + 1, end - at - 1);
        const auto called = [&](const auto& one) { return std::string_view{one.name} == word; };
        if (std::ranges::contains(things, word) || std::ranges::any_of(roles, called) ||
            std::ranges::any_of(parts, called))
            continue;
        return fail("nobody and nothing is called '$", xr_string(word.data(), word.size()), "'");
    }
    return true;
}

bool Reader::words(const xr_string& language, const LuaValue& value, Languages& to)
{
    xr_vector<xr_string> variants;
    if (is_text(value))
        variants.push_back(value.s);
    else if (is_table(value) && value.keys.empty())
        for (const LuaValue& one : value.arr)
        {
            if (!is_text(one))
                return fail("'", language, "' is a text or a list of texts");
            variants.push_back(one.s);
        }
    if (variants.empty() || std::ranges::any_of(variants, [](const xr_string& one) { return one.empty(); }))
        return fail("'", language, "' is a text or a list of texts");
    if (variants.size() > 32)
        return fail("'", language, "' has more than 32 variants");
    if (!std::ranges::all_of(variants, [&](const xr_string& one) { return tokens(one); }))
        return false;
    to.emplace_back(language, std::move(variants));
    return true;
}

bool Reader::all_words(const LuaValue& value, Languages& to)
{
    if (!is_table(value) || value.keys.empty() || !value.arr.empty())
        return fail("it is written { rus = \"...\", eng = \"...\" }");
    for (size_t i = 0; i < value.keys.size(); ++i)
        if (!is_language(value.keys[i]))
            return fail("there is no language '", value.keys[i], "'");
        else if (!words(value.keys[i], value.vals[i], to))
            return false;
    return true;
}

// { cry = { rus = { ... }, eng = { ... }, bandit = { rus = { ... }, eng = { ... } } }, ... }
bool Reader::put_together(const LuaValue& value)
{
    if (!is_table(value) || value.keys.empty() || !value.arr.empty())
        return fail("'parts' is written { name = { rus = \"...\", eng = \"...\" } }");
    xr_vector<Part> all; // (`parts` is empty as yet: a part has no other part in it)
    for (size_t i = 0; i < value.keys.size(); ++i)
    {
        Part part{.name = value.keys[i]};
        where = "parts." + part.name;
        if (std::ranges::contains(things, std::string_view{part.name}) ||
            std::ranges::contains(roles, part.name, &Role::name))
            return fail("the name stands for something else already");
        const LuaValue& texts = value.vals[i];
        LuaValue plain;
        plain.type = LuaValue::Table;
        for (size_t k = 0; is_table(texts) && k < texts.keys.size(); ++k)
        {
            const xr_string& key = texts.keys[k];
            if (is_language(key))
            {
                plain.set(key, LuaValue(texts.vals[k]));
                continue;
            }
            const bool arm = std::ranges::contains(arms, std::string_view{key});
            if (!arm && row_named(rules.communities, key) == none8)
                return fail("there is no language, faction or weapon '", key, "'");
            if (arm && !story.on)
                return fail("a weapon is one of the `doer`: the story is `on` nothing");
            if (!all_words(texts.vals[k], part.cases.emplace_back(key, Languages{}).second))
                return false;
        }
        if (!all_words(plain, part.plain))
            return false;
        all.push_back(std::move(part));
    }
    parts = std::move(all);
    where.clear();
    return true;
}

// { { as = { faction = {"bandit"} }, rus = "...", eng = "..." }, ... }: other words of a line for whoever is such a one.
bool Reader::voices_of(const LuaValue& value, const xr_string& label, Remark& remark)
{
    if (!is_table(value) || value.arr.empty() || !value.keys.empty() || value.arr.size() > 32)
        return fail("'voices' is a list of { as = { ... }, rus = \"...\", eng = \"...\" }, 32 at most");
    remark.first_voice = u16(voices.size());
    remark.voices = u8(value.arr.size());
    for (size_t i = 0; i < value.arr.size(); ++i)
    {
        const LuaValue& one = value.arr[i];
        const xr_string name = label + "~" + xr_string(std::to_string(i + 1).c_str());
        where = name;
        if (!is_table(one) || !one.arr.empty())
            return fail("a voice is written { as = { ... }, rus = \"...\", eng = \"...\" }");
        Voice voice{.first_term = u16(terms.size())};
        Languages texts;
        for (size_t k = 0; k < one.keys.size(); ++k)
        {
            const xr_string& key = one.keys[k];
            if (key == "as" ? !of_somebody(one.vals[k], remark.role, false) :
                    key == "when" ? !when(one.vals[k]) :
                    is_language(key) ? !words(key, one.vals[k], texts) :
                                       !fail("a voice has no '", key, "'"))
                return false;
        }
        if (!counted(voice.first_term, voice.terms))
            return false;
        if (!voice.terms)
            return fail("whose voice is it? 'as' says who speaks so, 'when' what else is asked");
        if (texts.empty())
            return fail("nothing is said: rus = \"...\", eng = \"...\"");
        for (const auto& [language, variants] : texts)
            voice.words.count = std::max(voice.words.count, u8(variants.size()));
        voices.push_back(voice);
        manners.emplace_back(name, std::move(texts));
    }
    where = label;
    return true;
}

bool Reader::line(const LuaValue& value, const u8 step, const xr_string& label)
{
    if (!is_table(value))
        return fail("a line is a table");
    Remark remark;
    remark.step = step;
    remark.first_term = u16(terms.size());
    remark.first_effect = u16(effects.size());
    remark.first_stir = u16(stirs.size());
    // Who comes says that he comes, and that he was cheated.
    const bool by_helper = step == Turns::Coming || step == Turns::Cheated;
    if (by_helper || step == Turns::Dead || step == Turns::Silence)
        remark.role = 1;
    Languages texts;
    const LuaValue* doing = nullptr;
    for (size_t i = 0; i < value.keys.size(); ++i)
    {
        const xr_string& key = value.keys[i];
        const LuaValue& field = value.vals[i];
        if (key == "who" || key == "to")
        {
            if (!role(key, field, key == "who" ? remark.role : remark.to))
                return false;
        }
        else if (key == "after")
        {
            if (is_table(field) && field.arr.size() == 2)
            {
                if (!span(key, field.arr[0], remark.least) || !span(key, field.arr[1], remark.most))
                    return false;
            }
            else
            {
                if (!span(key, field, remark.least))
                    return false;
                remark.most = remark.least + remark.least / g_unsaid->after_longer_by;
            }
            if (remark.most < remark.least)
                return fail("'after' goes from the shorter span to the longer one");
        }
        else if (key == "wait")
        {
            if (!span(key, field, remark.patience))
                return false;
        }
        else if (key == "when")
        {
            if (!when(field))
                return false;
        }
        else if (key == "does" || key == "stirs" || key == "voices")
            continue; // after everything else: their conditions lie apart
        else if (key == "lines")
        {
            if (step >= Turns::Coming)
                return fail("only a line of 'lines' has lines of its own");
            branches.push_back({&field, label, remarks.size()});
        }
        else if (key == "tells" || key == "ends")
        {
            if (!truth(key, field, key == "tells" ? remark.tells : remark.ends))
                return false;
        }
        else if (is_language(key))
        {
            if (!words(key, field, texts))
                return false;
        }
        else
            return fail("a line has no '", key, "'");
    }
    if (!counted(remark.first_term, remark.terms))
        return false;
    if (texts.empty())
        return fail("nothing is said: rus = \"...\", eng = \"...\"");
    if ((doing = value.get("does")))
    {
        if (!is_table(*doing) || !doing->keys.empty() || doing->arr.size() > 8)
            return fail("'does' is a list of what the line does");
        const bool one = !doing->arr.empty() && is_text(doing->arr[0]);
        if (one ? !deed(*doing) : !std::ranges::all_of(doing->arr, [&](const LuaValue& each) { return deed(each); }))
            return false;
    }
    if ((doing = value.get("stirs")))
    {
        if (!is_table(*doing) || doing->arr.empty() || doing->arr.size() > 4)
            return fail("'stirs' is a list of what readers may do");
        const bool one = is_text(doing->arr[0]);
        if (one ? !stir(*doing) : !std::ranges::all_of(doing->arr, [&](const LuaValue& each) { return stir(each); }))
            return false;
    }
    if ((doing = value.get("voices")) && !voices_of(*doing, label, remark))
        return false;
    remark.effects = u8(effects.size() - remark.first_effect);
    remark.stirs = u8(stirs.size() - remark.first_stir);
    if (remark.tells && !story.on)
        return fail("'tells' hands on what happened: the story is `on` nothing");
    if (remark.ends && !branches.empty() && branches.back().of == remarks.size())
        return fail("a line that `ends` the story has no lines of its own");
    for (const auto& [language, variants] : texts)
        remark.words.count = std::max(remark.words.count, u8(variants.size()));
    remarks.push_back(remark);
    lines.emplace_back(label, std::move(texts));
    return true;
}

// One line, or several of which the first that fits is said.
bool Reader::step_of(const LuaValue& value, const u8 step, const xr_string& label)
{
    where = label;
    if (!is_table(value))
        return fail("a line is a table");
    if (value.arr.empty())
        return line(value, step, label);
    if (!value.keys.empty())
        return fail("a line, or a list of lines of which the first that fits is said");
    for (size_t i = 0; i < value.arr.size(); ++i)
    {
        const xr_string of_these = label + "." + xr_string(std::to_string(i + 1).c_str());
        where = of_these;
        if (!line(value.arr[i], step, of_these))
            return false;
    }
    return true;
}

// What is said one after another. The steps of a list have numbers in a row; a branch has its own after all of those.
bool Reader::lines_from(const LuaValue& value, const xr_string& label)
{
    if (!is_table(value) || value.arr.empty() || !value.keys.empty())
        return fail("'lines' is a list of what is said");
    if (steps + value.arr.size() > 100)
        return fail("a story has a hundred lines at most");
    for (size_t i = 0; i < value.arr.size(); ++i)
    {
        const size_t first = remarks.size();
        ++steps;
        if (!step_of(value.arr[i], steps, label + xr_string(std::to_string(i + 1).c_str())))
            return false;
        for (Remark& remark : std::span(remarks).subspan(first))
        {
            remark.passed = i + 1 < value.arr.size() ? u8(steps + 1) : u8(0);
            remark.next = remark.ends ? u8(0) : remark.passed;
        }
    }
    return true;
}

bool Reader::cast(const LuaValue& value)
{
    if (!is_table(value) || value.keys.empty() || !value.arr.empty())
        return fail("'cast' is written { somebody = { ... }, another = { ... } }");
    const bool asks = story.call != CallKind::None || story.offer;
    bool taken[Limits::roles]{};
    if (story.on)
    {
        roles.push_back({"doer", 2});
        roles.push_back({"victim", 3});
        taken[2] = taken[3] = true;
    }
    if (asks)
    {
        roles.push_back({"helper", 1});
        taken[1] = true;
    }
    if (!event.empty())
    {
        roles.push_back({"other", 3});
        taken[3] = true;
    }
    if (story.offer == 1 << u32(OfferKind::Killer))
    {
        roles.push_back({"wanted", 3});
        taken[3] = true;
    }
    story.cast = 0;
    for (size_t i = 0; i < value.keys.size(); ++i)
    {
        const xr_string& name = value.keys[i];
        if (const auto known = std::ranges::find(roles, name, &Role::name); known != roles.end())
        {
            // Whom the matter itself names is counted on once he stands in the cast.
            if (known->slot != 1)
                story.cast |= u8(1u << known->slot);
            continue;
        }
        if (!is_table(value.vals[i]))
            return fail("'", name, "' of the cast is written { condition = value }, {} when nothing is asked of him");
        const auto free = std::ranges::find(taken, false);
        if (free == std::end(taken))
            return fail("the cast is too large: '", name, "' has no place in it");
        const u8 slot = u8(free - taken);
        *free = true;
        roles.push_back({name, slot});
        if (!value.vals[i].flag("later", false))
            story.cast |= u8(1u << slot);
        else if (!slot)
            return fail("the first of the cast is not cast later");
    }
    if (!(story.cast & 1))
        return fail("'cast' names nobody who writes");
    for (size_t i = 0; i < value.keys.size(); ++i)
    {
        where = "cast." + value.keys[i];
        const auto one = std::ranges::find(roles, value.keys[i], &Role::name);
        if (!of_somebody(value.vals[i], one->slot, false))
            return false;
    }
    where.clear();
    return true;
}

bool Reader::head(const xr_string& key, const LuaValue& value)
{
    s32 number = 0;
    if (key == "on")
    {
        const u8 kind = is_text(value) ? names::find(names::entries, value.s) : none8;
        if (kind == none8 || !kind)
            return fail("'on': nothing that happens is called '", value.s, "'");
        story.on = kind;
        return true;
    }
    if (key == "event")
    {
        event = value.s;
        return (is_text(value) && !event.empty()) || fail("'event' is the name the scripts of the game call it by");
    }
    if (key == "offer")
    {
        u64 kinds = 0;
        if (!mask(key, value, among(names::offers), kinds))
            return false;
        story.offer = u8(kinds);
        return true;
    }
    if (key == "call")
    {
        u8 kind = 0;
        if (!name(key, value, among(names::calls), kind) || !kind)
            return fail("'call': there is no '", value.s, "'");
        story.call = CallKind(kind);
        return true;
    }
    if (key == "good")
        return name(key, value, among(names::goods), story.good);
    if (key == "pay")
    {
        if (!whole_number(key, value, 0, 100, number))
            return false;
        story.pay = number * 10;
        return true;
    }
    if (key == "long")
        return truth(key, value, story.slow);
    if (key == "urgent")
        return truth(key, value, story.urgent);
    if (key == "own_net")
        return truth(key, value, story.faction);
    if (key == "to_player")
        return truth(key, value, story.direct);
    if (key == "weight")
    {
        if (!whole_number(key, value, 1, 1000, number))
            return false;
        story.weight = number * 10;
        return true;
    }
    if (key == "loud")
    {
        if (!whole_number(key, value, 0, 100, number))
            return false;
        story.loud = u8(number);
        return true;
    }
    if (key == "rest")
    {
        if (is_text(value) && value.s == "never")
        {
            story.rest = never;
            return true;
        }
        return span(key, value, story.rest);
    }
    if (key == "reach")
        return span(key, value, story.reach);
    constexpr std::string_view elsewhere[]{
        "story", "id", "edit", "off", "cast", "when", "parts", "lines", "face", "thanks"};
    if (std::ranges::contains(elsewhere, std::string_view{key}) || names::find(names::turns, key) != none8)
        return true;
    return fail("a story has no '", key, "'");
}

bool Reader::read(const LuaValue& file, const xr_string& name)
{
    story.name = name;
    if (!file.arr.empty())
        return fail("a story is written { name = value }: its lines stand in `lines`");
    // What happens again is told again. A story of its own, which nothing caused, is lived through once.
    const bool caused = std::ranges::any_of(
        std::initializer_list<pcstr>{"on", "event", "offer", "call"}, [&](const pcstr by) { return file.get(by); });
    story.rest = caused && !file.flag("long", false) ? g_unsaid->caused_rest : never;
    for (size_t i = 0; i < file.keys.size(); ++i)
        if (!head(file.keys[i], file.vals[i]))
            return false;
    if ((story.offer != 0) + (story.on != 0) + !event.empty() > 1)
        return fail("a story has one beginning: `on`, `event` or `offer`");
    if (story.offer && story.call != CallKind::None)
        return fail("an `offer` is a call of its own kind already");
    const bool asks = story.call != CallKind::None || story.offer;
    if (story.call == CallKind::Missing && !story.on)
        return fail("somebody is missed `on = \"missing\"` or by an `offer`");
    if (story.good != none8)
    {
        const bool sold = story.call == CallKind::Sale;
        if (!sold && story.call != CallKind::Goods)
            return fail("'good' is of a call for goods and of a sale");
        if (story.good == Goods::Arms || story.good == Goods::Kit || (!sold && story.good == Goods::Artefacts))
            return fail("'good': it is meals, dressings or rounds, and in a sale artefacts too");
    }
    // Under fire nobody waits for his turn.
    story.urgent |= story.call == CallKind::Attacked;
    if (asks && (story.slow || story.direct))
        return fail("a call is neither `long` nor `to_player`");

    const LuaValue* const people = file.get("cast");
    if (!people)
        return fail("there is no 'cast'");
    if (!cast(*people))
        return false;
    if (const LuaValue* const conditions = file.get("when"); conditions && !when(*conditions))
        return false;
    if (!counted(0, story.terms))
        return false;
    if (const LuaValue* const pieces = file.get("parts"); pieces && !put_together(*pieces))
        return false;

    const LuaValue* const all = file.get("lines");
    if (!all)
        return fail("there is no 'lines'");
    if (!lines_from(*all, {}))
        return false;
    for (size_t i = 0; i < branches.size(); ++i)
    {
        const Branch branch = branches[i];
        where = branch.label;
        remarks[branch.of].next = u8(steps + 1);
        if (!lines_from(*branch.lines, branch.label + "."))
            return false;
    }
    // Of a need of somebody another may tell.
    const u8 opens = remarks.front().role;
    where = "lines";
    if (opens && !story.offer)
        return fail("the first of the cast writes the first line");
    if (!(story.cast >> opens & 1))
        return fail("whoever writes the first line is there from the beginning");
    if (std::ranges::any_of(remarks, [&](const Remark& one) { return one.step == 1 && one.role != opens; }))
        return fail("all choices of the first line are written by the same one");
    for (size_t i = 0; i < std::size(names::turns); ++i)
    {
        const LuaValue* const turn = file.get(names::turns[i]);
        if (!turn)
            continue;
        const u8 step = u8(Turns::Coming + i);
        where = names::turns[i];
        if (!asks && step != Turns::Dead && step != Turns::Silence)
            return fail("only a call has such a line");
        if (!step_of(*turn, step, names::turns[i]))
            return false;
    }
    for (const pcstr which : {"face", "thanks"})
    {
        const LuaValue* const aside = file.get(which);
        if (!aside)
            continue;
        where = which;
        Languages texts;
        if (!all_words(*aside, texts))
            return false;
        asides.emplace_back(which, std::move(texts));
    }
    where.clear();
    if (remarks.size() > 0xff)
        return fail("a story has 255 lines at most, every choice counted");
    // (Whoever writes to the player is there to be answered, and an event has come of itself already.)
    const bool comes = asks || story.direct || !event.empty() ||
        std::ranges::any_of(remarks, [](const Remark& one) { return one.effects || one.stirs || one.tells; });
    return comes ||
        fail("nothing comes of it: no line `does`, `stirs` or `tells` anything and nobody is called");
}

// ---- all of them together -------------------------------------------------------------------------------------------

struct File
{
    xr_string name;
    const Source* source = nullptr;
    LuaValue data;
};

xr_string name_of(const Source& source, const LuaValue& data)
{
    xr_string name = data.text("id");
    if (name.empty())
    {
        name = source.file;
        if (const size_t slash = name.find_last_of("\\/"); slash != xr_string::npos)
            name.erase(0, slash + 1);
        if (const size_t dot = name.rfind(extension); dot != xr_string::npos)
            name.erase(dot);
    }
    return source.id.empty() ? name : source.id + "/" + name;
}

void append(Rules& rules, Reader& read)
{
    const auto beyond = [](const auto& rows) { return u16(rows.size()); };
    const u16 terms = beyond(rules.terms), effects = beyond(rules.effects), stirs = beyond(rules.stirs),
              voices = beyond(rules.voices);
    // The texts of a line or of a voice, by their names.
    const auto told = [&](const xr_string& label, Languages& texts, Words& words) {
        words.first = u32(rules.texts.size());
        const xr_string line = read.story.name + "/" + label;
        for (u32 variant = 0; variant < words.count; ++variant)
            rules.texts.push_back(line + "/" + xr_string(std::to_string(variant + 1).c_str()));
        s_texts.lines[line] = std::move(texts);
    };
    if (!read.event.empty())
    {
        const auto known = std::ranges::find(rules.events, read.event);
        read.story.event = u16(known - rules.events.begin() + 1);
        if (known == rules.events.end())
            rules.events.push_back(read.event);
    }
    read.story.first_term = terms;
    read.story.first_remark = beyond(rules.remarks);
    read.story.remarks = u8(read.remarks.size());
    for (size_t i = 0; i < read.remarks.size(); ++i)
    {
        Remark& remark = read.remarks[i];
        remark.first_term = u16(remark.first_term + terms);
        remark.first_effect = u16(remark.first_effect + effects);
        remark.first_stir = u16(remark.first_stir + stirs);
        remark.first_voice = u16(remark.first_voice + voices);
        told(read.lines[i].first, read.lines[i].second, remark.words);
    }
    for (size_t i = 0; i < read.voices.size(); ++i)
    {
        read.voices[i].first_term = u16(read.voices[i].first_term + terms);
        told(read.manners[i].first, read.manners[i].second, read.voices[i].words);
    }
    for (Stir& stir : read.stirs)
        stir.first_term = u16(stir.first_term + terms);
    rules.terms.insert(rules.terms.end(), read.terms.begin(), read.terms.end());
    rules.effects.insert(rules.effects.end(), read.effects.begin(), read.effects.end());
    rules.stirs.insert(rules.stirs.end(), read.stirs.begin(), read.stirs.end());
    rules.voices.insert(rules.voices.end(), read.voices.begin(), read.voices.end());
    rules.remarks.insert(rules.remarks.end(), read.remarks.begin(), read.remarks.end());
    for (auto& [which, texts] : read.asides)
        s_texts.lines[read.story.name + "/" + which] = std::move(texts);
    s_texts.casts[read.story.name] = std::move(read.roles);
    s_texts.parts[read.story.name] = std::move(read.parts);
    rules.stories.push_back(std::move(read.story));
}

bool full(const Rules& rules, const Reader& read)
{
    constexpr size_t most = 0xffff;
    return rules.stories.size() + 1 > 4096 || rules.terms.size() + read.terms.size() > most ||
        rules.effects.size() + read.effects.size() > most || rules.stirs.size() + read.stirs.size() > most ||
        rules.voices.size() + read.voices.size() > most || rules.remarks.size() + read.remarks.size() > most;
}

// ---- how a line reads -----------------------------------------------------------------------------------------------

constexpr std::string_view forms[]{
    "who", "whom", "whom_one", "by", "by_one", "first", "last", "faction"};

// A faction, a family of beasts or a kind of goods, by the rows the life has for them: they, of them, of one of them,
// by them, by one of them. What has no such form is named as it is.
xr_string word(const pcstr kind, const std::string_view of, const std::string_view form)
{
    const pcstr which = form == "whom" ? "_of_" : form == "whom_one" ? "_of_one_" : form == "by" ? "_by_" :
        form == "by_one" ? "_by_one_" : "_";
    const auto row = [&](const std::string_view name) -> xr_string {
        const xr_string id =
            xr_string("st_dead_air_x64_life_word_") + kind + which + xr_string(name.data(), name.size());
        STRING_VALUE text;
        return StringTable().translate(id.c_str(), text) ? xr_string(text.c_str()) : xr_string();
    };
    xr_string found = row(of);
    if (found.empty())
        found = row("any");
    return found.empty() && *(which + 1) ? word(kind, of, {}) : found;
}

// A file is in UTF-8 or in the page of the language it speaks.
xr_string spoken(const std::string_view text, const std::string_view language)
{
    return Utf8ToPage(IsUtf8(text) ? xr_string(text) : PageToUtf8(text, Localization::language(language).page));
}

// The texts of the language, or of the one that stands in for it, and which it is.
std::pair<const xr_vector<xr_string>*, std::string_view> in_tongue(
    const Languages& texts, const std::string_view language)
{
    for (const xr_string& tongue : Localization::order(language))
        for (const auto& [spoken_in, variants] : texts)
            if (spoken_in == tongue)
                return {&variants, spoken_in};
    return {&texts.front().second, texts.front().first};
}

// The first and the last word of a name.
xr_string part_of(const xr_string& name, const std::string_view form)
{
    const size_t space = form == "first" ? name.find(' ') : name.rfind(' ');
    if (space == xr_string::npos)
        return name;
    return form == "first" ? name.substr(0, space) : name.substr(space + 1);
}
} // namespace

void Read(Rules& rules, const std::span<const Source> sources, xr_vector<xr_string>& faults)
{
    s_texts = {};
    rules.stories.clear();
    rules.remarks.clear();
    rules.terms.clear();
    rules.effects.clear();
    rules.stirs.clear();
    rules.voices.clear();
    rules.events.clear();

    const auto say = [&](const Source& source, const xr_string& error) {
        faults.push_back(
            (source.id.empty() ? source.file : "[" + source.id + "] " + source.file) + ": left out - " + error);
    };
    xr_vector<File> files;
    const auto named = [&](const xr_string& name) { return std::ranges::find(files, name, &File::name); };
    for (const Source& source : sources)
    {
        File file{.source = &source};
        xr_string error;
        if (!XMS::ReadLuaData(source.text.c_str(), source.text.size(), file.data, error) || !is_table(file.data))
        {
            say(source, error.empty() ? "a story file returns one table" : error);
            continue;
        }
        if (!XMS::UpgradeLuaData(file.data, "story", version, nullptr, true, error))
        {
            say(source, error);
            continue;
        }
        if (const xr_string changed = file.data.text("edit"); !changed.empty())
        {
            const auto it = named(changed);
            if (it == files.end())
                say(source, "there is no story '" + changed + "' to change");
            else if (file.data.flag("off", false))
                files.erase(it);
            else
                for (size_t i = 0; i < file.data.keys.size(); ++i)
                    if (file.data.keys[i] != "edit" && file.data.keys[i] != "story")
                        it->data.set(file.data.keys[i], LuaValue(file.data.vals[i]));
            continue;
        }
        file.name = name_of(source, file.data);
        if (file.name.find('/') != xr_string::npos && source.id.empty())
            say(source, "the name of a story has no '/' in it");
        else if (named(file.name) != files.end())
            say(source, "there is another story '" + file.name + "'");
        else if (!file.data.flag("off", false))
            files.push_back(std::move(file));
    }
    for (const File& file : files)
    {
        Reader read(rules);
        if (!read.read(file.data, file.name))
            say(*file.source, read.error);
        else if (full(rules, read))
            say(*file.source, "there are too many stories");
        else
            append(rules, read);
    }
}

void Read(Rules& rules, xr_vector<xr_string>& faults)
{
    xr_vector<Source> sources;
    FS_FileSet found;
    FS.file_list(found, "$game_data$", FS_ListFiles, "stories" DELIMITER "*.storyasset");
    for (const FS_File& file : found)
    {
        const xr_string name = file.name.c_str();
        IReader* reader = FS.r_open("$game_data$", name.c_str());
        if (!reader)
            continue;
        sources.push_back({{}, name, {static_cast<const char*>(reader->pointer()), size_t(reader->elapsed())}});
        FS.r_close(reader);
    }
    // What a module lays under gamedata\stories has come with the game's: there it replaces and adds. The rest is told
    // in the games the module is made for.
    for (const XMS::Module& module : XMS::Modules())
    {
        if (!XMS::ModuleApplies(module))
            continue;
        xr_vector<xr_string> files;
        XMS::ListFilesRelative(module.root.c_str(), "*.storyasset", true, files);
        for (xr_string& file : files)
        {
            const xr_string where = xr_lowered(file);
            if (where.starts_with("gamedata\\") || where.starts_with("gamedata/"))
                continue;
            Source source{module.id, file, {}};
            if (ReadDiskFile((module.root + file).c_str(), source.text) == DiskRead::Done)
                sources.push_back(std::move(source));
            else
                faults.push_back("[" + module.id + "] " + file + ": cannot be read");
        }
    }
    Read(rules, sources, faults);
}

xr_string Text(const std::string_view name, const std::string_view language)
{
    const size_t slash = name.rfind('/');
    if (slash == std::string_view::npos)
        return {};
    const auto line = s_texts.lines.find(name.substr(0, slash));
    if (line == s_texts.lines.end())
        return {};
    u32 variant = 1;
    std::from_chars(name.data() + slash + 1, name.data() + name.size(), variant);
    const auto [variants, tongue] = in_tongue(line->second, language);
    return spoken((*variants)[(std::max(variant, 1u) - 1) % variants->size()], tongue);
}

namespace
{
// "<story>/<line>/<variant>"
std::string_view story_of(const std::string_view id) { return id.substr(0, id.rfind('/', id.rfind('/') - 1)); }

// The words of one line: names, places and numbers are put in where its `$words` stand.
class Wording
{
    const State& s;
    const Rules& r;
    const Said& m_said;
    const Ear& m_ear;
    const std::string_view m_language;
    const xr_vector<Role>* m_cast = nullptr;
    const xr_vector<Part>* m_parts = nullptr;
    xr_string m_line;

    template <typename Rows>
    static std::string_view name_in(const Rows& rows, const u32 row)
    {
        return row < rows.size() ? std::string_view{rows[row].name} : std::string_view{"any"};
    }
    u8 community_of(const Serial serial) const
    {
        const Index i = serial == the_player ? none : s.person(serial);
        return serial == the_player ? s.player.community : i == none ? none8 : s.people[i].community;
    }
    // A flag of what `about` is, and its row.
    u32 about(const u8 flag) const { return m_said.flags & flag ? m_said.about : ~0u; }

    xr_string person(const Serial serial, const std::string_view form, const std::string_view of_faction) const
    {
        if (form == "faction")
            return word("faction", name_in(r.communities, community_of(serial)), of_faction);
        const xr_string name = serial == the_player ? m_ear.player : xr_string(s.name(s.name_of(serial)));
        return form == "first" || form == "last" ? part_of(name, form) : name;
    }
    xr_string thing(const std::string_view what, const std::string_view form) const
    {
        const u32 good = about(EntryFlags::Good);
        const auto kind = [&](const u32 of) {
            return word("good", of < std::size(names::goods) ? names::goods[of] : "any", form);
        };
        if (what == "place")
            return m_ear.where ? m_ear.where(m_said.place, m_said.vertex) : xr_string();
        if (what == "beasts")
            return word("family", name_in(r.families, about(EntryFlags::Beasts)), form);
        if (what == "faction")
            return word("faction", name_in(r.communities, about(EntryFlags::Community)), form);
        if (what == "good")
            return kind(good);
        if (what == "thing")
        {
            const u32 of = good < std::size(names::goods) ? good : u32(Goods::Artefacts);
            const xr_string name = m_ear.thing ? m_ear.thing(m_said.who, of) : xr_string();
            return name.empty() ? kind(of) : name;
        }
        return xr_string(std::to_string(m_said.amount).c_str()); // money, count, hours
    }
    // A text for the case that fits, drawn by the line, so that it reads the same every time.
    xr_string part(const Part& of) const
    {
        const Languages* texts = &of.plain;
        const auto take = [&](const std::string_view name) {
            const auto it = std::ranges::find_if(of.cases, [&](const auto& one) { return one.first == name; });
            if (name.empty() || it == of.cases.end())
                return false;
            texts = &it->second;
            return true;
        };
        if (!of.cases.empty() && !take(name_in(r.communities, community_of(m_said.who))) && m_ear.arm &&
            m_said.cast[2] != nobody &&
            std::ranges::any_of(
                of.cases, [](const auto& one) { return std::ranges::contains(arms, std::string_view{one.first}); }))
            take(m_ear.arm(m_said.cast[2]));
        const auto [variants, tongue] = in_tongue(*texts, m_language);
        Dice dice{s.seed ^ 0x7061727473ull, m_said.number ? m_said.number : m_said.talk, u32(&of - m_parts->data())};
        return spoken((*variants)[dice.below(u32(variants->size()))], tongue);
    }

    // A sentence begins with a capital, whatever word stands there.
    void put(const xr_string& words)
    {
        const size_t last = m_line.find_last_not_of(' ');
        bool begins = last == xr_string::npos;
        if (!begins && last + 1 < m_line.size())
        {
            size_t sign = CharacterBefore(m_line, last + 1);
            begins = std::u32string_view{U".!?\u2026"}.contains(NextCharacter(m_line, sign));
        }
        m_line += begins ? Capitalised(words) : words;
    }

public:
    Wording(const LifeView::World& world, const Said& said, const std::string_view id, const Ear& ear)
        : s(*world.state), r(*world.rules), m_said(said), m_ear(ear), m_language(ear.language)
    {
        const std::string_view story = story_of(id);
        if (const auto cast = s_texts.casts.find(story); cast != s_texts.casts.end())
            m_cast = &cast->second;
        if (const auto parts = s_texts.parts.find(story); parts != s_texts.parts.end())
            m_parts = &parts->second;
    }

    void say(const xr_string& text, const bool within = false)
    {
        const auto word_from = [&](const size_t from) {
            size_t end = from;
            while (end < text.size() && u8(text[end]) < 0x80 && (std::isalnum(u8(text[end])) || text[end] == '_'))
                ++end;
            return std::string_view{text}.substr(from, end - from);
        };
        for (size_t at = 0; at < text.size();)
        {
            if (text[at] != '$')
            {
                const size_t next = std::min(text.find('$', at), text.size());
                put(text.substr(at, next - at));
                at = next;
                continue;
            }
            const std::string_view name = word_from(at + 1);
            at += 1 + name.size();
            const auto form_here = [&](const std::string_view otherwise) {
                if (at >= text.size() || text[at] != '.')
                    return otherwise;
                const std::string_view form = word_from(at + 1);
                if (!std::ranges::contains(forms, form))
                    return otherwise;
                at += 1 + form.size();
                return form;
            };
            const auto called = [&](const auto& one) { return std::string_view{one.name} == name; };
            if (m_parts && !within)
                if (const auto one = std::ranges::find_if(*m_parts, called); one != m_parts->end())
                {
                    say(part(*one), true);
                    continue;
                }
            const std::string_view form = form_here("who");
            const std::string_view of_faction = form == "faction" ? form_here("who") : form;
            if (name == "player")
                put(person(the_player, form, of_faction));
            else if (std::ranges::contains(things, name))
                put(thing(name, form));
            else if (m_cast)
                if (const auto one = std::ranges::find_if(*m_cast, called); one != m_cast->end())
                    put(person(m_said.cast[one->slot], form, of_faction));
        }
    }
    [[nodiscard]] xr_string line() { return std::move(m_line); }
};

xr_string put_in(const LifeView::World& world, const Said& said, const std::string_view id, const Ear& ear)
{
    Wording wording(world, said, id, ear);
    wording.say(Text(id, ear.language));
    return wording.line();
}
} // namespace

xr_string Say(const LifeView::World& world, const Said& said, const Ear& ear)
{
    return world && said.text < world.rules->texts.size() ? put_in(world, said, world.rules->texts[said.text], ear) :
        xr_string();
}

xr_string Aside(const LifeView::World& world, const Said& said, const pcstr which, const Ear& ear)
{
    if (!world || said.text >= world.rules->texts.size())
        return {};
    string32 variant;
    xr_sprintf(variant, "/%u", said.talk % 32 + 1);
    const std::string_view story = story_of(world.rules->texts[said.text]);
    return put_in(world, said, xr_string(story.data(), story.size()) + "/" + which + variant, ear);
}
} // namespace LifeStories
