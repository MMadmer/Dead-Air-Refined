// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The reader of dead_air_x64_life.ltx (docs/dead-air/MODDING.md). The head of that file says how its
// values are written; what they mean lies in xrLife/Rules.h, under the same names.
#include "StdAfx.h"
#include "run/life_rules.h"

#include "alife/life_seats.h"
#include "base/factions.h"
#include "run/life_measures.h"
#include "run/life_stories.h"

#include "xrLife/Names.h"

#include "xrCommon/xr_map.h"
#include "xrCommon/xr_set.h"
#include "xrXms/xms_core.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <utility>

namespace LifeRules
{
namespace
{
using namespace life;

// ---- the names of the enumerations ----------------------------------------------------------------------------------

constexpr pcstr outing_names[]{"go", "trade", "visit", "search", "patrol", "guide", "leaving", "relief", "hunt", "toll",
    "missing", "caravan", "raid", "answer", "study"};
static_assert(std::size(outing_names) == size_t(OutingKind::Study) + 1);

constexpr pcstr may_names[]{"never", "asked", "always"};
static_assert(std::size(may_names) == size_t(May::Always) + 1);

constexpr pcstr reach_names[]{"level", "home", "near", "anywhere"};
static_assert(std::size(reach_names) == size_t(Reach::Anywhere) + 1);

constexpr pcstr council_names[]{"none", "contract", "base", "faction"};
static_assert(std::size(council_names) == size_t(Council::Faction) + 1);

constexpr pcstr pair_names[]{"own", "neutral", "prey", "war", "blood"};
static_assert(std::size(pair_names) == size_t(PairKind::Blood) + 1);

constexpr pcstr seat_names[]{
    "bed", "fire", "post", "walk", "lookout", "counter", "bench", "shelter", "field", "ground"};
static_assert(std::size(seat_names) == size_t(SeatKind::Count));

constexpr pcstr show_names[]{"stands", "guards", "walks", "sits", "sleeps"};
static_assert(std::size(show_names) == size_t(Show::Sleeps) + 1);

constexpr pcstr scheme_names[]{"campfire", "sleep", "animpoint", "sniper", "camper", "guard", "point", "walker",
    "collector", "patrol", "home", "surge", "exclusive"};
static_assert(std::size(scheme_names) == size_t(LifeSeats::JobClass::Count));

constexpr pcstr aim_names[]{"savings", "kit", "faction", "person", "debt", "centre", "region"};
static_assert(std::size(aim_names) == size_t(Dream::Aim::Region) + 1);

constexpr pcstr curve_names[]{"beasts", "interval", "anomalies", "wave", "boldness", "supply", "yield"};
static_assert(std::size(curve_names) == Curves::Count);

// ---- the tables of the file -----------------------------------------------------------------------------------------

// A table is a section, or with '_' at its end all sections that begin so.
namespace tables
{
constexpr std::string_view world = "life", rank = "life_rank", zone = "life_zone", news = "life_news",
                           faction = "life_faction_", pair = "life_pair_", squad = "life_squad_",
                           calling = "life_calling_", days = "life_day_", activity = "life_activity_",
                           outing = "life_outing_", dream = "life_dream_", origin = "life_origin_",
                           family = "life_family_", hazard = "life_hazard_", curve = "life_curve_",
                           region = "life_region_", goods = "life_goods_", module = "life_module_";
}

constexpr std::string_view the_others = "default";
constexpr pcstr relations_of_game = "game_relations";

xr_string joined(const std::initializer_list<std::string_view> parts)
{
    xr_string all;
    for (const std::string_view one : parts)
        all.append(one);
    return all;
}

std::string_view name_of(const CInifile::Sect* const section)
{
    return {section->Name.c_str(), section->Name.size()};
}

// The sections of a table, which the settings keep sorted by their names.
std::span<CInifile::Sect* const> sections_of(const CInifile& settings, const std::string_view table)
{
    const CInifile::Root& all = settings.sections();
    const auto first = std::ranges::partition_point(
        all, [&](const CInifile::Sect* const section) { return name_of(section) < table; });
    const auto end = std::partition_point(
        first, all.end(), [&](const CInifile::Sect* const section) { return name_of(section).starts_with(table); });
    return {first, end};
}

// ---- values ---------------------------------------------------------------------------------------------------------

constexpr char lowered(const char letter)
{
    return letter >= 'A' && letter <= 'Z' ? char(letter - 'A' + 'a') : letter;
}

bool same(const std::string_view a, const std::string_view b) { return std::ranges::equal(a, b, {}, lowered, lowered); }

std::string_view trimmed(std::string_view text)
{
    while (!text.empty() && u8(text.front()) <= ' ')
        text.remove_prefix(1);
    while (!text.empty() && u8(text.back()) <= ' ')
        text.remove_suffix(1);
    return text;
}

// What lies before the first `sign` and behind it; without one nothing lies behind.
std::pair<std::string_view, std::string_view> cut(const std::string_view text, const char sign)
{
    const size_t at = std::min(text.find(sign), text.size());
    return {trimmed(text.substr(0, at)), trimmed(text.substr(std::min(at + 1, text.size())))};
}

template <typename Run>
void each_of(std::string_view list, const Run& run)
{
    while (!list.empty())
    {
        const size_t end = std::min(list.find(','), list.size());
        if (const std::string_view item = trimmed(list.substr(0, end)); !item.empty())
            run(item);
        list.remove_prefix(std::min(end + 1, list.size()));
    }
}

bool listed(const std::string_view list, const std::string_view name)
{
    bool found = false;
    each_of(list, [&](const std::string_view item) { found = found || same(item, name); });
    return found;
}

// "-0.25" as thousandths, whatever the language of the system writes; what is finer than one of them is dropped.
std::optional<s32> thousandths(std::string_view text)
{
    const bool below = text.starts_with('-');
    if (below || text.starts_with('+'))
        text.remove_prefix(1);
    s64 value = 0;
    u32 digits = 0, places = 0;
    bool point = false;
    for (const char sign : text)
    {
        if (sign == '.' && !point)
        {
            point = true;
            continue;
        }
        if (sign < '0' || sign > '9' || value > 0x7fffffff)
            return {};
        ++digits;
        if (places == 3)
            continue;
        value = value * 10 + (sign - '0');
        places += point;
    }
    for (; places < 3; ++places)
        value *= 10;
    if (!digits || value > 0x7fffffff)
        return {};
    return s32(below ? -value : value);
}

// A share as the file writes it, whatever the language of the system writes.
xr_string share_text(const s32 value)
{
    string32 text;
    xr_sprintf(text, "%s%d.%03d", value < 0 ? "-" : "", std::abs(value) / whole, std::abs(value) % whole);
    std::string_view said = text;
    said.remove_suffix(said.size() - 1 - said.find_last_not_of('0'));
    if (said.ends_with('.'))
        said.remove_suffix(1);
    return xr_string(said);
}

xr_string time_text(const Time value)
{
    const auto [unit, sign] = value % day == 0 ? std::pair(day, 'd') :
        value % hour == 0                      ? std::pair(hour, 'h') :
                                                 std::pair(minute, 'm');
    string32 text;
    xr_sprintf(text, "%u%c", value / unit, sign);
    return text;
}

std::optional<s64> number(const std::string_view text)
{
    s64 value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end != text.data() + text.size())
        return {};
    return value;
}

std::optional<Time> duration(std::string_view text)
{
    Time unit = minute;
    if (text.ends_with('m') || text.ends_with('h') || text.ends_with('d'))
    {
        unit = text.back() == 'd' ? day : text.back() == 'h' ? hour : minute;
        text.remove_suffix(1);
    }
    const auto count = thousandths(text);
    if (!count || *count < 0)
        return {};
    const s64 seconds = s64(*count) * unit / whole;
    if (seconds >= s64(never))
        return {};
    return Time(seconds);
}

std::optional<bool> answer(const std::string_view text)
{
    for (const pcstr yes : {"yes", "true", "on", "1"})
        if (same(text, yes))
            return true;
    for (const pcstr no : {"no", "false", "off", "0"})
        if (same(text, no))
            return false;
    return {};
}

struct Span // of numbers, both among them
{
    s64 least = 0, most = 0;
};

// "2-5", or a single number.
std::optional<Span> between(const std::string_view text)
{
    const auto [from, to] = cut(text, '-');
    const auto least = number(from), most = to.empty() ? least : number(to);
    if (!least || !most || *least > *most)
        return {};
    return Span{*least, *most};
}

struct Clock // hours of the day; `from` above `to` goes over midnight
{
    u8 from = 0, to = 24;
    [[nodiscard]] u32 mask() const
    {
        u32 hours = 0;
        for (u32 at = from; at != to; at = at + 1 == 24 && to != 24 ? 0 : at + 1)
            hours |= 1u << at;
        return hours;
    }
};

// "18-22", the last not among them, or a single hour.
std::optional<Clock> clock_of(const std::string_view text)
{
    const auto [first, last] = cut(text, '-');
    const auto from = number(first), to = !last.empty() ? number(last) : from ? std::optional(*from + 1) : from;
    if (!from || !to || *from < 0 || *from > 23 || *to < 0 || *to > 24 || *from == *to)
        return {};
    return Clock{u8(*from), u8(*to == 0 ? 24 : *to)};
}

std::optional<u32> hours_of_day(const std::string_view text)
{
    u32 hours = 0;
    bool good = true;
    each_of(text, [&](const std::string_view item) {
        const auto some = clock_of(item);
        good = good && some;
        if (some)
            hours |= some->mask();
    });
    if (!good || !hours)
        return {};
    return hours;
}

// "0:1, 30:0.9": days and what they give.
std::optional<Curve> points_of(const std::string_view text)
{
    Curve curve;
    bool good = true;
    each_of(text, [&](const std::string_view item) {
        const auto [at, value] = cut(item, ':');
        const auto of_age = number(at);
        const auto gives = thousandths(value);
        good = good && of_age && gives && curve.count < Curve::most && *of_age >= 0 && *of_age < 100000 &&
            (!curve.count || curve.points[curve.count - 1].at < *of_age);
        if (good)
            curve.points[curve.count++] = {s32(*of_age), *gives};
    });
    if (!good || !curve.count)
        return {};
    return curve;
}

// ---- names of rows --------------------------------------------------------------------------------------------------

// Asks a table, or the names of an enumeration, for the index of a name; none8 for one that is not there.
template <typename Table>
auto among(const Table& rows)
{
    return [&rows](const std::string_view name) {
        for (size_t i = 0; i < rows.size(); ++i)
            if (same(rows[i].name, name))
                return u8(i);
        return none8;
    };
}

template <size_t Count>
auto among(const pcstr (&all)[Count])
{
    return [&all](const std::string_view name) { return names::find(all, name); };
}

u32 text_named(Rules& rules, const std::string_view name)
{
    if (rules.texts.empty())
        rules.texts.emplace_back();
    if (name.empty())
        return 0;
    const auto known = std::ranges::find_if(rules.texts, [&](const xr_string& text) { return text == name; });
    const u32 index = u32(known - rules.texts.begin());
    if (known == rules.texts.end())
        rules.texts.emplace_back(name);
    return index;
}

// ---- rows -----------------------------------------------------------------------------------------------------------

using Keys = xr_set<xr_string, std::less<>>;

struct Reader
{
    const CInifile& settings;
    Rules& rules;
    xr_vector<xr_string>& faults;
    xr_map<xr_string, Keys, std::less<>> keys; // by the table: all that a section of it may have

    void fault(const std::initializer_list<std::string_view> words)
    {
        xr_string line = joined(words);
        if (!std::ranges::contains(faults, line))
            faults.push_back(std::move(line));
    }
};

template <size_t Count>
struct Acts // as a row names them, before anybody fills the gaps
{
    std::optional<May> by[Count], others;
    [[nodiscard]] May operator[](const size_t index) const
    {
        return by[index] ? *by[index] : others.value_or(May::Always);
    }
};

// A section, and after it those that say what it leaves out. What is no good is told and counts as not written; a key
// none of them has leaves its value as it stands.
class Row
{
    Reader& m_reader;
    Keys& m_keys;
    xr_vector<xr_string> m_sections;
    const xr_string* m_from;
    bool m_all_written{};

public:
    Row(Reader& reader, const std::string_view table, xr_vector<xr_string> sections)
        : m_reader(reader), m_keys(reader.keys[xr_string(table)]), m_sections(std::move(sections)),
          m_from(&m_sections.front())
    {
    }
    Row(const Row&) = delete;
    Row& operator=(const Row&) = delete;

    // Asks one section after the other until what one of them says is taken.
    template <typename Take>
    bool first_of(const pcstr key, const Take& take)
    {
        m_keys.emplace(key);
        for (const xr_string& section : m_sections)
        {
            if (!m_reader.settings.line_exist(section.c_str(), key))
                continue;
            m_from = &section;
            const pcstr value = m_reader.settings.r_string(section.c_str(), key);
            if (take(trimmed(value ? value : "")))
                return true;
        }
        if (m_all_written)
            m_reader.fault({"[", m_sections.back(), "] has no ", key});
        return false;
    }
    // Every key it is asked for has to stand in one of its sections.
    void all_written() { m_all_written = true; }

    std::optional<std::string_view> find(const pcstr key)
    {
        std::optional<std::string_view> said;
        first_of(key, [&said](const std::string_view text) {
            said = text;
            return true;
        });
        return said;
    }

    void wrong(const std::string_view key, const std::string_view value, const std::string_view why)
    {
        m_reader.fault({"[", *m_from, "] ", key, " = ", value, ": ", why});
    }

    // Keys somebody else reads.
    void also(const std::initializer_list<pcstr> others)
    {
        for (const pcstr key : others)
            m_keys.emplace(key);
    }

    template <typename Value, typename Parse>
    bool read(const pcstr key, Value& value, const Parse& parse, const pcstr meant)
    {
        return first_of(key, [&](const std::string_view text) {
            const auto parsed = parse(text);
            if (parsed)
                value = Value(*parsed);
            else
                wrong(key, text, meant);
            return bool(parsed);
        });
    }

    void share(const pcstr key, s32& value) { read(key, value, thousandths, "a number is meant"); }
    void time(const pcstr key, Time& value) { read(key, value, duration, "a time is meant, as 30m, 6h or 2d"); }
    void flag(const pcstr key, bool& value) { read(key, value, answer, "yes or no is meant"); }
    void hours(const pcstr key, u32& value) { read(key, value, hours_of_day, "hours are meant, as 6-11, 18-22"); }

    // 0 to 1 as hundredths.
    void hundredths(const pcstr key, u8& value)
    {
        read(key, value, hundredths_of, "a number from 0 to 1 is meant");
    }
    static std::optional<s32> hundredths_of(const std::string_view text)
    {
        const auto value = thousandths(text);
        if (!value || *value < 0 || *value > whole)
            return {};
        return *value / 10;
    }

    template <typename Value>
    bool count(const pcstr key, Value& value, const s64 least, const s64 most)
    {
        const auto within = [&](const std::string_view text) {
            const auto parsed = number(text);
            return parsed && *parsed >= least && *parsed <= most ? parsed : std::nullopt;
        };
        return read(key, value, within, "a whole number within its bounds is meant");
    }

    // The numbers of the systems (life_measures.h): what lies out of its bounds counts as not written.
    void share(const pcstr key, s32& value, const s32 least, const s32 most)
    {
        bounded(key, value, thousandths, least, most, share_text);
    }
    void time(const pcstr key, Time& value, const Time least, const Time most)
    {
        bounded(key, value, duration, least, most, time_text);
    }
    template <typename Value, typename Parse, typename Bound, typename Text>
    void bounded(const pcstr key, Value& value, const Parse& parse, const Bound least, const Bound most, const Text& text)
    {
        first_of(key, [&](const std::string_view said) {
            const auto parsed = parse(said);
            const bool good = parsed && *parsed >= least && *parsed <= most;
            if (good)
                value = Value(*parsed);
            else
                wrong(key, said, joined({text(least), " to ", text(most), " is meant"}));
            return good;
        });
    }

    // As many shares as the row has places for, each within the bounds.
    void shares_of(const pcstr key, const std::span<s32> values, const s32 least, const s32 most)
    {
        first_of(key, [&](const std::string_view said) {
            std::array<s32, 8> found{};
            size_t filled = 0;
            bool good = true;
            each_of(said, [&](const std::string_view item) {
                const auto parsed = thousandths(item);
                good = good && parsed && *parsed >= least && *parsed <= most && filled < values.size();
                if (good)
                    found[filled++] = *parsed;
            });
            good = good && filled == values.size();
            if (good)
                std::copy_n(found.begin(), filled, values.begin());
            else
                wrong(key, said, joined({"as many numbers as the base game has are meant, each ", share_text(least), " to ",
                    share_text(most)}));
            return good;
        });
    }

    void night(const pcstr key, Night& value)
    {
        first_of(key, [&](const std::string_view said) {
            const auto parsed = clock_of(said);
            const u32 to = parsed ? parsed->to % 24u : 0;
            const bool good = parsed && parsed->from != to;
            if (good)
                value = {parsed->from, to};
            else
                wrong(key, said, "the hours from dusk to dawn are meant, as 22-5");
            return good;
        });
    }

    void span(const pcstr key, u8& least, u8& most, const s64 lowest, const s64 highest, const s64 less = 0)
    {
        Span found;
        const auto within = [&](const std::string_view text) {
            const auto parsed = between(text);
            return parsed && parsed->least >= lowest && parsed->most <= highest ? parsed : std::nullopt;
        };
        if (!read(key, found, within, "a number or two within their bounds are meant, as 2-5"))
            return;
        least = u8(found.least - less);
        most = u8(found.most - less);
    }
    void steps(u8& least, u8& most) { span("steps", least, most, 1, Limits::steps, 1); }

    void stay(Time& least, Time& most)
    {
        const auto text = find("stay");
        if (!text)
            return;
        const auto [from, to] = cut(*text, '-');
        const auto first = duration(from), last = to.empty() ? first : duration(to);
        if (!first || !last || *first > *last)
            return wrong("stay", *text, "a time or two are meant, as 30m-2h");
        least = *first;
        most = *last;
    }

    template <typename Find, typename Value>
    bool word(const pcstr key, const Find& find_name, Value& value)
    {
        const auto known = [&](const std::string_view text) {
            const u8 found = find_name(text);
            return found == none8 ? std::nullopt : std::optional(found);
        };
        return read(key, value, known, "there is no such name");
    }

    // Of a table, where an empty value is none.
    template <typename Find>
    void index(const pcstr key, const Find& find_name, u8& value)
    {
        first_of(key, [&](const std::string_view text) {
            const u8 found = text.empty() ? none8 : find_name(text);
            if (found == none8 && !text.empty())
            {
                wrong(key, text, "there is no such name");
                return false;
            }
            value = found;
            return true;
        });
    }

    // A bit for each name; a list of which no name is known says nothing.
    template <typename Find, typename Mask>
    void mask(const pcstr key, const Find& find_name, Mask& value)
    {
        first_of(key, [&](const std::string_view text) {
            u64 bits = 0;
            each_of(text, [&](const std::string_view name) {
                if (const u8 found = find_name(name); found < 64)
                    bits |= u64(1) << found;
                else
                    wrong(key, name, "there is no such name");
            });
            if (!bits && !text.empty())
                return false;
            value = Mask(bits);
            return true;
        });
    }

    // Pairs of a name and a number; "default" is for all that are not named. A list without a good pair says nothing.
    template <typename Find, typename Value, typename Parse>
    void pairs(const pcstr key, const Find& find_name, const std::span<Value> values, const Parse& parse)
    {
        first_of(key, [&](const std::string_view text) {
            u64 named = 0;
            std::optional<Value> others;
            each_of(text, [&](const std::string_view item) {
                const auto [name, value] = cut(item, ':');
                const auto parsed = parse(value);
                const bool rest = same(name, the_others);
                const u8 found = rest ? none8 : find_name(name);
                if (!parsed || (!rest && found >= values.size()))
                    return wrong(key, item, "a known name and its value are meant, as name:value");
                if (rest)
                {
                    others = Value(*parsed);
                    return;
                }
                values[found] = Value(*parsed);
                named |= u64(1) << found;
            });
            for (size_t i = 0; others && i < values.size(); ++i)
                if (!(named >> i & 1))
                    values[i] = *others;
            return named || others || text.empty();
        });
    }
    template <typename Find>
    void shares(const pcstr key, const Find& find_name, const std::span<s32> values)
    {
        pairs(key, find_name, values, thousandths);
    }

    template <typename Find, size_t Count>
    void acts(const pcstr key, const Find& find_name, Acts<Count>& values)
    {
        first_of(key, [&](const std::string_view text) {
            bool says = text.empty();
            each_of(text, [&](const std::string_view item) {
                const auto [name, value] = cut(item, ':');
                const u8 may = names::find(may_names, value);
                const bool rest = same(name, the_others);
                const u8 found = rest ? none8 : find_name(name);
                if (may == none8 || (!rest && found >= Count))
                    return wrong(key, item, "a known name and never, asked or always are meant");
                (rest ? values.others : values.by[found]) = May(may);
                says = true;
            });
            return says;
        });
    }

    // One value for each step of rank.
    template <typename Parse>
    std::optional<std::array<s32, Limits::steps>> by_step(const pcstr key, const Parse& parse)
    {
        const auto text = find(key);
        if (!text)
            return {};
        std::array<s32, Limits::steps> values{};
        u32 step = 0;
        bool good = true;
        each_of(*text, [&](const std::string_view item) {
            const auto value = parse(item);
            good = good && value && step < values.size();
            if (good)
                values[step] = s32(*value);
            ++step;
        });
        if (good && step == values.size())
            return values;
        wrong(key, *text, "four values are meant, one for each step of rank");
        return {};
    }

    void say(u32& text)
    {
        if (const auto name = find("say"))
            text = text_named(m_reader.rules, *name);
    }

    // The name of a row of curves, or the points themselves.
    void curve(const pcstr key, Curve& value)
    {
        first_of(key, [&](const std::string_view text) {
            if (const auto written = points_of(text))
            {
                value = *written;
                return true;
            }
            const xr_string section = joined({tables::curve, xr_lowered(text)});
            if (m_reader.settings.section_exist(section.c_str()))
                return Row(m_reader, tables::curve, {section}).points(value);
            wrong(key, text, "there is no such curve");
            return false;
        });
    }
    bool points(Curve& value)
    {
        return read("points", value, points_of, "points are meant, as 0:1, 30:0.9, their days rising");
    }
};

// The names of the rows of a table in their order.
xr_vector<xr_string> rows_of(Reader& reader, const std::string_view table, const size_t most)
{
    constexpr s32 usual_place = 100;
    struct Named
    {
        s32 order = usual_place;
        xr_string name;
    };
    xr_vector<Named> rows;
    for (const CInifile::Sect* const section : sections_of(reader.settings, table))
    {
        const std::string_view name = name_of(section).substr(table.size());
        if (name.empty() || name == the_others)
            continue;
        Named& row = rows.emplace_back();
        row.name = name;
        Row(reader, table, {xr_string(name_of(section))}).count("order", row.order, -1000000, 1000000);
    }
    std::ranges::stable_sort(rows, {}, &Named::order);

    xr_vector<xr_string> all;
    for (Named& row : rows)
        all.push_back(std::move(row.name));
    if (all.size() > most)
    {
        string64 count;
        xr_sprintf(count, "%zu", most);
        reader.fault({"[", table, all[most], "] is one row too many: ", count, " of its table are taken"});
        all.resize(most);
    }
    return all;
}

template <typename Table>
void name_rows(Reader& reader, const std::string_view table, const size_t most, Table& rows)
{
    for (xr_string& name : rows_of(reader, table, most))
        rows.emplace_back().name = std::move(name);
}

// Runs through a table with the section of each row.
template <typename Table, typename Run>
void each_row(Reader& reader, const std::string_view table, Table& rows, const Run& run)
{
    for (auto& one : rows)
    {
        Row row(reader, table, {joined({table, one.name})});
        run(row, one);
    }
}

// ---- the tables -----------------------------------------------------------------------------------------------------

// What a module sets of a section for the games it is made for goes before what the game says, the last module first.
xr_vector<xr_string> with_modules(const std::string_view of_module, const std::string_view section)
{
    xr_vector<xr_string> sections;
    const auto& modules = XMS::Modules();
    for (auto it = modules.rbegin(); it != modules.rend(); ++it)
        if (XMS::ModuleApplies(*it))
            sections.push_back(joined({of_module, xr_lowered(it->id)}));
    sections.emplace_back(section);
    return sections;
}

// The numbers of the systems: those of configs\engine\life_measures.ltx, before them [life_fights] and the rest, and before
// these [life_fights_<module>].
void read_measures(Reader& reader)
{
    each_measures(reader.rules.measures, [&reader](const std::string_view section, auto& numbers) {
        const xr_string of_module = joined({section, "_"});
        xr_vector<xr_string> sections = with_modules(of_module, section);
        sections.push_back(engine_section(section));
        Row row(reader, section, std::move(sections));
        row.all_written();
        list_measures(row, numbers);
        reader.keys[of_module] = reader.keys[xr_string(section)];
    });
}

void read_limits(Reader& reader)
{
    Limit& limit = reader.rules.limit;
    Row row(reader, tables::world, with_modules(tables::module, tables::world));
    row.also({"neutral", "never_falls", "radio_things", "not_beasts"});
    row.pairs("needs", among(names::needs), std::span<s32>(reader.rules.needs_period), duration);

    constexpr s64 many = 1000000;
    const std::pair<pcstr, u32*> counts[]{{"bodies_at_place", &limit.bodies_at_place},
        {"bodies_on_level", &limit.bodies_on_level},
        {"campaigns", &limit.campaigns}, {"least_faction", &limit.least_faction}, {"party_least", &limit.party_least},
        {"party_most", &limit.party_most}, {"air_stories", &limit.air_stories}, {"air_talks", &limit.air_talks}};
    for (const auto& [key, value] : counts)
        row.count(key, *value, 0, many);
    row.flag("air_enemies", limit.air_enemies);
    row.flag("manners", limit.manners);
    row.count("entries_kept", limit.entries_kept, 0, Limits::entries);
    row.count("caravan_people", limit.caravan_people, 1, many);
    // The border the game itself draws, unless the row has another one.
    constexpr pcstr border = "attitude_neutal_threshold";
    if (reader.settings.line_exist(relations_of_game, border))
        limit.hostile_below = reader.settings.r_s32(relations_of_game, border);
    row.count("hostile_below", limit.hostile_below, -many, many);

    const std::pair<pcstr, s32*> shares[]{{"raid_tension", &limit.raid_tension},
        {"campaign_tension", &limit.campaign_tension}, {"truce_tension", &limit.truce_tension},
        {"tension_killed", &limit.tension_killed}, {"tension_robbed", &limit.tension_robbed},
        {"tension_place", &limit.tension_place}, {"tension_day", &limit.tension_day},
        {"largest_share", &limit.largest_share}, {"pace", &limit.pace}, {"habit", &limit.habit},
        {"near_best", &limit.near_best}, {"losses", &limit.losses}, {"wounded", &limit.wounded},
        {"dead_band", &limit.dead_band}, {"two_parties_below", &limit.two_parties_below},
        {"answer_chance", &limit.answer_chance}, {"order_below", &limit.order_below},
        {"caravan_days", &limit.caravan_days}, {"robbed_share", &limit.robbed_share},
        {"attack_war", &limit.attack_war}, {"attack_blood", &limit.attack_blood}, {"demand", &limit.demand},
        {"captive", &limit.captive}, {"clearly", &limit.clearly}, {"toll", &limit.toll}};
    for (const auto& [key, value] : shares)
        row.share(key, *value);

    const std::pair<pcstr, Time*> times[]{{"body_lies", &limit.body_lies}, {"truce", &limit.truce},
        {"wound", &limit.wound}, {"wound_treated", &limit.wound_treated}, {"fear_half", &limit.fear_half},
        {"road_half", &limit.road_half}, {"round", &limit.round}, {"cleared_least", &limit.cleared_least},
        {"cleared_mean", &limit.cleared_mean},
        {"rank_class", &limit.rank_class}, {"air_pause", &limit.air_pause}, {"air_story", &limit.air_story},
        {"air_person", &limit.air_person}, {"air_least", &limit.air_least}, {"air_news", &limit.air_news},
        {"paid", &limit.paid}, {"call_reach", &limit.call_reach}};
    for (const auto& [key, value] : times)
        row.time(key, *value);
    reader.keys[xr_string(tables::module)] = reader.keys[xr_string(tables::world)];
}

using Said = Acts<Limits::communities>; // of one outing, who may

xr_vector<Said> read_outings(Reader& reader)
{
    Rules& rules = reader.rules;
    xr_vector<Said> who;
    each_row(reader, tables::outing, rules.outings, [&](Row& row, Outing& outing) {
        if (const u8 kind = names::find(outing_names, outing.name); kind != none8)
            outing.kind = OutingKind(kind);
        row.word("kind", among(outing_names), outing.kind);
        row.mask("goal", among(names::places), outing.goal);
        row.share("weight", outing.weight);
        row.span("people", outing.least, outing.most, 1, 100);
        row.hours("hours", outing.hours);
        row.stay(outing.stay_least, outing.stay_most);
        row.shares("meets", among(names::needs), outing.meets);
        row.count("pay", outing.pay, 0, 10000000);
        row.flag("secret", outing.secret);
        row.say(outing.say);
        row.acts("who", among(rules.communities), who.emplace_back());
    });
    return who;
}

void read_callings(Reader& reader)
{
    Rules& rules = reader.rules;
    each_row(reader, tables::calling, rules.callings, [&](Row& row, Calling& calling) {
        row.also({"people", "marks"});
        row.shares("outings", among(rules.outings), std::span(calling.outings).first(rules.outings.size()));
        row.index("day", among(rules.days), calling.day);
        row.steps(calling.least_step, calling.most_step);
        row.flag("service", calling.service);
        row.flag("leads", calling.leads);
    });
}

void read_activities(Reader& reader)
{
    Rules& rules = reader.rules;
    each_row(reader, tables::activity, rules.activities, [&](Row& row, Activity& activity) {
        activity.seats = 1u << u32(SeatKind::Ground);
        row.mask("seats", among(seat_names), activity.seats);
        row.mask("schemes", among(scheme_names), activity.schemes);
        row.hours("hours", activity.hours);
        row.stay(activity.least, activity.most);
        row.shares("meets", among(names::needs), activity.meets);
        row.shares("callings", among(rules.callings), std::span(activity.callings).first(rules.callings.size()));
        row.shares("traits", among(names::traits), activity.traits);
        row.steps(activity.least_step, activity.most_step);
        row.flag("duty", activity.duty);
        row.flag("lit", activity.lit);
        row.flag("ill", activity.ill);
        row.flag("emission", activity.emission);
        row.word("show", among(show_names), activity.show);
        row.say(activity.say);
    });
}

// The keys of a day are its hours, so they are read as they come.
void read_days(Reader& reader)
{
    Rules& rules = reader.rules;
    constexpr u32 full_day = 0xffffff;
    each_row(reader, tables::days, rules.days, [&](Row& row, DayTable& table) {
        const auto activity_named = among(rules.activities);
        u32 covered = 0;
        const xr_string section = joined({tables::days, table.name});
        for (const CInifile::Item& item : reader.settings.r_section(section.c_str()).Data)
        {
            const std::string_view key = item.first ? item.first.c_str() : "";
            if (key.empty() || key == "order")
                continue;
            const std::string_view value = item.second ? trimmed(item.second.c_str()) : std::string_view();
            row.also({item.first.c_str()});
            const auto some = clock_of(key);
            if (!some)
            {
                row.wrong(key, value, "the key is meant to be hours, as 6-8");
                continue;
            }
            DayTable::Band& band = table.bands.emplace_back();
            band.from = some->from;
            band.to = some->to;
            covered |= some->mask();
            each_of(value, [&](const std::string_view pair) {
                const auto [name, number_of] = cut(pair, ':');
                const auto weight = thousandths(number_of);
                const u8 activity = activity_named(name);
                if (!weight || *weight < 0 || (activity == none8 && name != "outing"))
                    row.wrong(key, pair, "an occupation or outing and its weight are meant");
                else
                    (activity == none8 ? band.outing : band.weights[activity]) = *weight;
            });
        }
        std::ranges::sort(table.bands, {}, &DayTable::Band::from);
        if (covered != full_day)
            reader.fault({"[", section, "] leaves out hours of the day"});
    });
}

void read_steps(Reader& reader)
{
    Rules& rules = reader.rules;
    rules.steps.resize(Limits::steps);
    Row row(reader, tables::rank, {xr_string(tables::rank)});
    // A name is the number at which that rank of the game begins.
    const auto rank = [&reader](const std::string_view text) {
        std::optional<s64> value = number(text);
        if (!value)
        {
            RelationTable ranks;
            ranks.read_list(reader.settings, relations_of_game, "rating");
            if (const int named = ranks.find(xr_string(text).c_str()); named != RelationTable::none)
                value = ranks.begin_of(named);
        }
        return value && *value >= 0 && *value <= 0xffff ? value : std::nullopt;
    };
    const auto each = [&](const auto& values, const auto& run) {
        for (u32 i = 0; values && i < rules.steps.size(); ++i)
            run(rules.steps[i], (*values)[i]);
    };
    each(row.by_step("from", rank), [](Step& step, const s32 value) { step.from = u16(value); });
    each(row.by_step("alone", Row::hundredths_of), [](Step& step, const s32 value) { step.alone = u8(value); });
    each(row.by_step("led", Row::hundredths_of), [](Step& step, const s32 value) { step.led = u8(value); });
    each(row.by_step("leads", answer), [](Step& step, const s32 value) { step.leads = value != 0; });
    each(row.by_step("night_road", answer), [](Step& step, const s32 value) { step.night_road = value != 0; });
    each(row.by_step("outer_post", answer), [](Step& step, const s32 value) { step.outer_post = value != 0; });

    constexpr pcstr keys[Limits::steps]{"acts_1", "acts_2", "acts_3", "acts_4"};
    for (u32 i = 0; i < Limits::steps; ++i)
    {
        Acts<Limits::outings> acts;
        row.acts(keys[i], among(rules.outings), acts);
        for (size_t outing = 0; outing < rules.outings.size(); ++outing)
            rules.steps[i].acts[outing] = acts[outing];
    }
}

xr_string section_of(const Community& community) { return joined({tables::faction, xr_lowered(community.name)}); }

void read_communities(Reader& reader, const xr_vector<Said>& who)
{
    Rules& rules = reader.rules;
    const xr_string rest = joined({tables::faction, the_others});
    for (size_t index = 0; index < rules.communities.size(); ++index)
    {
        Community& community = rules.communities[index];
        const xr_string own = section_of(community);
        community.known = reader.settings.section_exist(own.c_str());
        Row row(reader, tables::faction, {own, rest});
        row.also({"sources"});

        // What the faction says of an outing goes first, then what the outing says of the faction, then the harder of
        // what both say of all the others.
        Acts<Limits::outings> acts;
        row.acts("acts", among(rules.outings), acts);
        for (size_t i = 0; i < rules.outings.size(); ++i)
            community.acts[i] = acts.by[i] ? *acts.by[i] :
                who[i].by[index]           ? *who[i].by[index] :
                                             std::min(acts.others.value_or(May::Always),
                                                 who[i].others.value_or(May::Always));

        row.word("reach", among(reach_names), community.reach);
        row.mask("beyond", among(rules.outings), community.beyond);
        row.flag("titled", community.titled);
        row.word("council", among(council_names), community.council);
        row.mask("joins", among(rules.communities), community.joins);
        row.span("people", community.least, community.most, 1, 100);
        row.shares("callings", among(rules.callings), std::span(community.callings).first(rules.callings.size()));
        row.index("day", among(rules.days), community.day);
        row.curve("population", community.population);
        row.curve("outposts", community.outposts);
        row.share("breaks_at", community.breaks_at);
        row.share("newcomers", community.newcomers);
        row.flag("spared", community.spared);
        row.flag("lamps", community.lamps);
        row.flag("radio", community.radio);
        row.flag("speaks", community.speaks);
        row.flag("cries", community.cries);
        row.flag("open", community.open);
        row.flag("needs", community.needs);
        row.flag("warns", community.warns);
        row.flag("pays_toll", community.pays_toll);
        row.flag("outer_posts_at_night", community.outer_posts_at_night);
        row.flag("wages", community.wages);
        row.index("turns_into", among(rules.communities), community.turns_into);
        row.share("dream_savings", community.dream_savings);
    }
    const auto known = among(rules.communities);
    for (const xr_string& name : rows_of(reader, tables::faction, size_t(-1)))
        if (known(name) == none8)
            reader.fault({"[", tables::faction, name, "] is of a community the game does not have"});
}

// What a community thinks of each other one before anything has happened, in the order of the game's list.
xr_vector<s16> relations_of(const CInifile& settings, const Community& community)
{
    constexpr pcstr relations = "communities_relations";
    constexpr s64 bound = 30000;
    xr_vector<s16> row;
    if (!settings.line_exist(relations, community.name.c_str()))
        return row;
    if (const pcstr numbers = settings.r_string(relations, community.name.c_str()))
        each_of(numbers, [&](const std::string_view item) {
            row.push_back(s16(std::clamp(number(item).value_or(0), -bound, bound)));
        });
    return row;
}

void read_pairs(Reader& reader)
{
    Rules& rules = reader.rules;
    const size_t count = rules.communities.size();
    rules.pairs.assign(count * count, {});
    const auto section = [](const std::string_view one, const std::string_view other) {
        return joined({tables::pair, one, "_", other});
    };
    xr_vector<xr_string> all;
    for (const Community& community : rules.communities)
        all.push_back(xr_lowered(community.name));
    const xr_string rest = joined({tables::pair, the_others});
    Keys known; // names a section of pairs may have
    known.insert(rest);

    for (size_t a = 0; a < count; ++a)
    {
        const xr_vector<s16> relations = relations_of(reader.settings, rules.communities[a]);
        const xr_string ours = section(all[a], the_others);
        known.insert(ours);
        for (size_t b = 0; b < count; ++b)
        {
            Pair& pair = rules.pairs[a * count + b];
            pair.relation = b < relations.size() ? relations[b] : s16(0);
            if (a == b)
            {
                pair.kind = PairKind::Own;
                continue;
            }
            const xr_string both = section(all[a], all[b]), back = section(all[b], all[a]);
            const xr_string theirs = section(all[b], the_others);
            known.insert(both);

            const auto kind = among(pair_names);
            pair.kind = pair.relation < rules.limit.hostile_below ? PairKind::War : PairKind::Neutral;
            if (!Row(reader, tables::pair, {both, back}).word("kind", kind, pair.kind))
            {
                PairKind of_a{}, of_b{};
                const bool says_a = Row(reader, tables::pair, {ours}).word("kind", kind, of_a);
                const bool says_b = Row(reader, tables::pair, {theirs}).word("kind", kind, of_b);
                if (says_a || says_b)
                    pair.kind = std::max(of_a, of_b);
                else
                    Row(reader, tables::pair, {rest}).word("kind", kind, pair.kind);
            }

            constexpr s32 bound = 5000;
            Row row(reader, tables::pair, {both, back, ours, theirs, rest});
            s32 drift = 2 * bound;
            row.count("drift", drift, 0, 2 * bound);
            pair.least = s16(std::clamp(pair.relation - drift, -bound, bound));
            pair.most = s16(std::clamp(pair.relation + drift, -bound, bound));
            row.count("least", pair.least, -bound, bound);
            row.count("most", pair.most, -bound, bound);
            row.flag("may_cross", pair.may_cross);
            s32 enmity = 0;
            row.share("enmity", enmity);
            pair.enmity = s16(std::clamp(enmity, 0, life::whole));
        }
    }
    for (const CInifile::Sect* const written : sections_of(reader.settings, tables::pair))
        if (!known.contains(name_of(written)))
            reader.fault({"[", name_of(written), "] does not name two communities of the game"});
}

void read_squads(Reader& reader)
{
    Rules& rules = reader.rules;
    each_row(reader, tables::squad, rules.squads, [&](Row& row, SquadKind& kind) {
        row.also({"squads"});
        Communities factions = 0; // (SquadKindOf reads these itself: here they are looked over.)
        u8 fewest = 0, most = 0;
        row.mask("factions", among(rules.communities), factions);
        row.span("people", fewest, most, 1, 100);

        Acts<Limits::outings> acts;
        row.acts("acts", among(rules.outings), acts);
        for (size_t i = 0; i < rules.outings.size(); ++i)
            kind.acts[i] = acts[i];
        row.count("least", kind.least, 1, 100);
        row.flag("snipers", kind.snipers);
        row.flag("guards_needed", kind.guards_needed);
        row.flag("only_orders", kind.only_orders);
        row.flag("leader", kind.leader);
    });
}

void read_lives(Reader& reader)
{
    Rules& rules = reader.rules;
    each_row(reader, tables::dream, rules.dreams, [&](Row& row, Dream& dream) {
        row.word("aim", among(aim_names), dream.aim);
        row.share("weight", dream.weight);
        row.steps(dream.least_step, dream.most_step);
        row.count("amount", dream.amount, 0, 10000000);
        row.flag("leaves", dream.leaves);
        row.shares("outings", among(rules.outings), std::span(dream.outings).first(rules.outings.size()));
        row.say(dream.say);
    });
    const auto trait = [](const std::string_view text) {
        const auto value = number(text);
        return value && *value >= -100 && *value <= 100 ? value : std::nullopt;
    };
    each_row(reader, tables::origin, rules.origins, [&](Row& row, Origin& origin) {
        row.share("weight", origin.weight);
        row.mask("factions", among(rules.communities), origin.communities);
        row.steps(origin.least_step, origin.most_step);
        row.pairs("traits", among(names::traits), std::span<s8>(origin.traits), trait);
        row.say(origin.say);
    });
}

void read_families(Reader& reader)
{
    Rules& rules = reader.rules;
    const xr_string rest = joined({tables::family, the_others});
    for (Family& family : rules.families)
    {
        Row row(reader, tables::family, {joined({tables::family, family.name}), rest});
        row.also({"sections", "classes", "species", "mass"});
        row.hours("hours", family.hours);
        row.mask("eats", among(rules.families), family.eats);
        row.flag("carrion", family.carrion);
        row.flag("people", family.people);
        row.share("weight", family.weight);
        row.share("growth", family.growth);
        row.count("range", family.range, 0, 10000);
        row.share("courage", family.courage);
        row.time("hungry_after", family.hungry_after);
        row.flag("migrates", family.migrates);
        row.flag("prey", family.prey);
        row.flag("rare", family.rare);
        row.flag("holds_ground", family.holds_ground);
        row.hundredths("least_hardness", family.least_hardness);
    }
}

void read_zone(Reader& reader)
{
    Rules& rules = reader.rules;
    each_row(reader, tables::hazard, rules.hazards, [&](Row& row, Hazard& hazard) {
        row.flag("emission", hazard.emission);
        row.time("warning", hazard.warning);
        row.time("length", hazard.length);
        row.time("spread", hazard.spread);
        row.share("harm", hazard.harm);
        row.share("hurts", hazard.hurts);
        row.share("turns", hazard.turns);
        row.count("most_turned", hazard.most_turned, 0, 255);
        row.count("turned_above_start", hazard.turned_above_start, 0, 255);
        row.share("driven", hazard.driven);
        row.count("migrating", hazard.migrating, 0, 1000);
        row.flag("fills_fields", hazard.fills_fields);
    });

    Zone& zone = rules.zone;
    Row row(reader, tables::zone, {xr_string(tables::zone)});
    row.also({"age_functions"});
    row.time("mark_half", zone.mark_half);
    row.count("mark_most", zone.mark_most, 0, 1000);
    row.share("nest_destroyed", zone.nest_destroyed);
    row.share("outpost_day", zone.outpost_day);
    row.share("base", zone.base);
    row.count("ceiling_days", zone.ceiling_days, 1, 10000);

    for (u32 i = 0; i < Curves::Count; ++i)
        Row(reader, tables::curve, {joined({tables::curve, curve_names[i]})}).points(zone.curves[i]);
    // Those a faction names are looked over too.
    for (const CInifile::Sect* const section : sections_of(reader.settings, tables::curve))
        if (Curve curve; name_of(section).size() > tables::curve.size())
            Row(reader, tables::curve, {xr_string(name_of(section))}).points(curve);
    for (const CInifile::Sect* const section : sections_of(reader.settings, tables::region))
        Row(reader, tables::region, {xr_string(name_of(section))}).also({"levels", "terrains"});
}

void read_goods(Reader& reader)
{
    each_row(reader, tables::goods, reader.rules.goods, [&](Row& row, Good& good) {
        row.also({"classes", "any", "none", "price_most", "price_least", "kept_sold"});
        row.share("a_day", good.a_day);
        row.share("least_days", good.least_days);
        row.share("meant_days", good.meant_days);
        row.count("price", good.price, 0, 10000000);
        row.flag("artefact", good.artefact);
    });
}

void read_news(Reader& reader)
{
    Rules& rules = reader.rules;
    rules.news.resize(size_t(EntryKind::Count));
    Row row(reader, tables::news, {xr_string(tables::news)});
    for (size_t kind = 1; kind < rules.news.size(); ++kind)
    {
        const pcstr key = names::entries[kind];
        const auto line = row.find(key);
        if (!line)
            continue;
        News& news = rules.news[kind];
        each_of(*line, [&](const std::string_view item) {
            const auto [name, value] = cut(item, ':');
            if (const auto weight = name == "weight" ? number(value) : std::nullopt;
                weight && *weight >= 0 && *weight <= 100)
                news.weight = s32(*weight);
            else if (name == "text")
                news.text = text_named(rules, value);
            else
                row.wrong(key, item, "weight:<0 to 100> and text:<name> are meant");
        });
    }
}

// A key nobody reads is a slip of the pen, and so is a section of no table.
void look_for_slips(Reader& reader)
{
    for (const CInifile::Sect* const section : sections_of(reader.settings, tables::world))
    {
        const std::string_view name = name_of(section);
        if (name.size() > tables::world.size() && name[tables::world.size()] != '_')
            continue;
        const auto table = std::ranges::find_if(reader.keys, [&](const auto& one) {
            return one.first.ends_with('_') ? name.starts_with(one.first) : name == one.first;
        });
        if (table == reader.keys.end())
        {
            reader.fault({"[", name, "] belongs to no table"});
            continue;
        }
        for (const CInifile::Item& item : section->Data)
            if (item.first && !table->second.contains(std::string_view(item.first.c_str())))
                reader.fault({"[", name, "] ", item.first.c_str(), ": there is no such key"});
    }
}

void read_all(Rules& rules, const CInifile& settings, const std::span<const xr_string> communities,
    xr_vector<xr_string>& faults)
{
    Reader reader{settings, rules, faults, {}};
    text_named(rules, {});

    // The rows know each other by their indices, so all of them are there before one is read.
    if (communities.size() > Limits::communities)
        reader.fault({"the game has more communities than the life takes, the rest live as the base game has them"});
    for (const xr_string& name : communities.first(std::min<size_t>(communities.size(), Limits::communities)))
        rules.communities.emplace_back().name = name;
    name_rows(reader, tables::outing, Limits::outings, rules.outings);
    name_rows(reader, tables::calling, Limits::callings, rules.callings);
    name_rows(reader, tables::activity, Limits::activities, rules.activities);
    name_rows(reader, tables::family, Limits::families, rules.families);
    name_rows(reader, tables::goods, Limits::goods, rules.goods);
    constexpr size_t most = none8;
    name_rows(reader, tables::days, most, rules.days);
    name_rows(reader, tables::squad, most, rules.squads);
    name_rows(reader, tables::dream, most, rules.dreams);
    name_rows(reader, tables::origin, most, rules.origins);
    name_rows(reader, tables::hazard, most, rules.hazards);

    read_limits(reader);
    read_measures(reader);
    const xr_vector<Said> who = read_outings(reader);
    read_callings(reader);
    read_activities(reader);
    read_days(reader);
    read_steps(reader);
    read_communities(reader, who);
    read_pairs(reader);
    read_squads(reader);
    read_lives(reader);
    read_families(reader);
    read_zone(reader);
    read_goods(reader);
    read_news(reader);
    look_for_slips(reader);
}

// ---- questions about the things of the game -------------------------------------------------------------------------

std::string_view said_of(const CInifile& settings, const xr_string& section, const pcstr key)
{
    const pcstr value = settings.line_exist(section.c_str(), key) ? settings.r_string(section.c_str(), key) : nullptr;
    return value ? trimmed(value) : std::string_view();
}

// Whether a section is one of the list, or comes from one of them. (Parents are known while modules are there.)
bool comes_from(const CInifile& settings, const xr_string& section, const std::string_view list, const u32 depth = 0)
{
    constexpr u32 deepest = 16;
    if (listed(list, section))
        return true;
    if (depth == deepest || !settings.section_exist(section.c_str()))
        return false;
    return std::ranges::any_of(settings.r_section(section.c_str()).XmsParents,
        [&](const shared_str& parent) { return comes_from(settings, parent.c_str(), list, depth + 1); });
}

// The first row whose list has the section itself; then the first whose list has what it comes from.
template <typename Table>
u8 row_of_section(const CInifile& settings, const std::string_view table, const Table& rows, const pcstr key,
    const xr_string& section)
{
    for (const bool itself : {true, false})
        for (size_t i = 0; i < rows.size(); ++i)
            if (const std::string_view list = said_of(settings, joined({table, rows[i].name}), key); !list.empty() &&
                (itself ? listed(list, section) : comes_from(settings, section, list)))
                return u8(i);
    return none8;
}

u8 family_of_creature(const Rules& rules, const CInifile& settings, const xr_string& creature)
{
    const auto row_by = [&](const pcstr key, const std::string_view name) {
        for (size_t i = 0; i < rules.families.size(); ++i)
            if (listed(said_of(settings, joined({tables::family, rules.families[i].name}), key), name))
                return u8(i);
        return none8;
    };
    const std::string_view of_class = said_of(settings, creature, "class");
    const std::string_view species = said_of(settings, creature, "species");
    if (of_class.empty())
        return none8;
    if (const u8 family = row_of_section(settings, tables::family, rules.families, "sections", creature);
        family != none8)
        return family;
    if (listed(said_of(settings, xr_string(tables::world), "not_beasts"), of_class))
        return none8;
    if (const u8 family = row_by("classes", of_class); family != none8)
        return family;
    // Of a class nobody has named: whoever has a character is a person, and whatever has no kin is a thing.
    if (species.empty() || settings.line_exist(creature.c_str(), "character_profile"))
        return none8;
    if (const u8 family = row_by("species", species); family != none8)
        return family;

    const s64 mass = thousandths(said_of(settings, creature, "ph_mass")).value_or(0);
    u8 nearest = none8;
    s64 least = 0;
    for (size_t i = 0; mass > 0 && i < rules.families.size(); ++i)
    {
        const xr_string section = joined({tables::family, rules.families[i].name});
        const s64 theirs = thousandths(said_of(settings, section, "mass")).value_or(0);
        if (theirs <= 0)
            continue;
        if (const s64 times = std::max(mass, theirs) * whole / std::min(mass, theirs);
            nearest == none8 || times < least)
        {
            nearest = u8(i);
            least = times;
        }
    }
    return nearest;
}

template <typename Run>
void each_member(const CInifile& settings, const xr_string& squad, const Run& run)
{
    for (const pcstr key : {"npc", "npc_random"})
        each_of(said_of(settings, squad, key), [&](const std::string_view name) { run(xr_lowered(name)); });
}

// How many a squad's section brings at most: those it names, and as many as it draws.
u32 people_of(const CInifile& settings, const xr_string& squad)
{
    u32 people = 0;
    each_of(said_of(settings, squad, "npc"), [&](std::string_view) { ++people; });
    if (said_of(settings, squad, "npc_random").empty())
        return people;
    s64 drawn = 1;
    each_of(said_of(settings, squad, "npc_in_squad"),
        [&](const std::string_view item) { drawn = std::max(drawn, number(item).value_or(0)); });
    return people + u32(std::min<s64>(drawn, 100));
}
} // namespace

std::shared_ptr<const life::Rules> Read(
    const CInifile& settings, const std::span<const xr_string> communities, xr_vector<xr_string>& faults)
{
    const auto rules = std::make_shared<life::Rules>();
    read_all(*rules, settings, communities, faults);
    rules->settle(faults);
    return rules;
}

std::shared_ptr<const life::Rules> Read()
{
    const RelationTable& table = ::factions().communities;
    xr_vector<xr_string> communities;
    for (int i = 0; i < table.size(); ++i)
        communities.emplace_back(table.name(i).c_str());

    xr_vector<xr_string> faults;
    const auto rules = std::make_shared<life::Rules>();
    read_all(*rules, *pSettings, communities, faults);
    LifeStories::Read(*rules, faults);
    rules->settle(faults);
    for (const xr_string& fault : faults)
        Msg("! [LIFE] %s", fault.c_str());
    return rules;
}

u8 FamilyOf(const life::Rules& rules, const CInifile& settings, const pcstr section)
{
    if (!section)
        return life::none8;
    const xr_string name = xr_lowered(section);
    // (A squad has a class of its own too, and no family by it.)
    u8 strongest = family_of_creature(rules, settings, name);
    if (strongest != life::none8)
        return strongest;
    each_member(settings, name, [&](const xr_string& member) {
        const u8 family = family_of_creature(rules, settings, member);
        if (family != life::none8 &&
            (strongest == life::none8 || rules.families[family].weight > rules.families[strongest].weight))
            strongest = family;
    });
    return strongest;
}

u8 CommunityOf(const life::Rules& rules, const CInifile& settings, const pcstr squad)
{
    if (!squad || FamilyOf(rules, settings, squad) != life::none8)
        return life::none8;
    const xr_string name = xr_lowered(squad);
    const auto known = among(rules.communities);
    if (const std::string_view faction = said_of(settings, name, "faction"); !faction.empty())
        return known(faction);
    u8 community = life::none8;
    each_member(settings, name, [&](const xr_string& member) {
        if (community == life::none8)
            community = known(said_of(settings, member, "community"));
    });
    return community;
}

u8 SquadKindOf(const life::Rules& rules, const CInifile& settings, const pcstr squad)
{
    if (!squad)
        return life::none8;
    const xr_string name = xr_lowered(squad);
    if (const u8 kind = row_of_section(settings, tables::squad, rules.squads, "squads", name); kind != life::none8)
        return kind;
    const u8 community = CommunityOf(rules, settings, squad);
    if (community == life::none8)
        return life::none8;
    const u32 people = people_of(settings, name);
    for (size_t i = 0; i < rules.squads.size(); ++i)
    {
        const xr_string section = joined({tables::squad, rules.squads[i].name});
        const std::string_view factions = said_of(settings, section, "factions");
        // (A kind that lives by the names of its squads alone is nobody else's.)
        if (factions.empty() ? !said_of(settings, section, "squads").empty() :
                               !listed(factions, rules.communities[community].name))
            continue;
        const auto fits = between(said_of(settings, section, "people"));
        if (!fits || (people >= fits->least && people <= fits->most))
            return u8(i);
    }
    return life::none8;
}

u8 CallingOf(const life::Rules& rules, const CInifile& settings, const pcstr section, const pcstr mark)
{
    if (section)
        if (const u8 calling =
                row_of_section(settings, tables::calling, rules.callings, "people", xr_lowered(section));
            calling != life::none8)
            return calling;
    if (mark && *mark)
        for (size_t i = 0; i < rules.callings.size(); ++i)
            if (listed(said_of(settings, joined({tables::calling, rules.callings[i].name}), "marks"), mark))
                return u8(i);
    return life::none8;
}

life::Communities SourceAt(const life::Rules& rules, const CInifile& settings, const pcstr terrain)
{
    life::Communities all = 0;
    if (terrain)
        for (size_t i = 0; i < rules.communities.size(); ++i)
            if (listed(said_of(settings, section_of(rules.communities[i]), "sources"), terrain))
                all |= life::community_bit(u8(i));
    return all;
}

xr_string RegionOf(const CInifile& settings, const pcstr terrain, const pcstr level)
{
    for (const auto& [key, name] : {std::pair{"terrains", terrain}, std::pair{"levels", level}})
        if (name)
            for (const CInifile::Sect* const section : sections_of(settings, tables::region))
                if (listed(said_of(settings, xr_string(name_of(section)), key), name))
                    return xr_string(name_of(section).substr(tables::region.size()));
    return level ? level : "";
}

bool IsNeutral(const CInifile& settings, const pcstr terrain)
{
    return terrain && listed(said_of(settings, xr_string(tables::world), "neutral"), terrain);
}

bool NeverFalls(const CInifile& settings, const pcstr terrain)
{
    return terrain && listed(said_of(settings, xr_string(tables::world), "never_falls"), terrain);
}

bool IsRadio(const CInifile& settings, const pcstr item)
{
    return item && listed(said_of(settings, xr_string(tables::world), "radio_things"), item);
}
} // namespace LifeRules
