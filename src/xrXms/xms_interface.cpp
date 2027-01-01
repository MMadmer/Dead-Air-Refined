// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "xms_interface.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

namespace XMS
{
const Tuning::Table<UsualBooster> g_usual_booster{"engine_module_boosters"};

namespace
{
std::string_view trimmed(std::string_view text)
{
    const size_t first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos)
        return {};
    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

// The words of a list through commas, until one of them is what is looked for.
template <typename Fits>
xr_string first_word(std::string_view list, Fits&& fits)
{
    while (!list.empty())
    {
        const size_t comma = list.find(',');
        const std::string_view word = trimmed(list.substr(0, comma));
        list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
        if (xr_string text(word); !word.empty() && fits(text.c_str()))
            return text;
    }
    return {};
}

bool is_kind(const pcstr word)
{
    return std::ranges::any_of(ThingKinds, [word](const pcstr kind) { return !xr_stricmp(kind, word); });
}

// A name of the whole game: of a node of a layout, of an event's argument.
bool plain_name(const std::string_view name)
{
    return !name.empty() && name.size() <= 48 &&
        std::ranges::all_of(name, [](const char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

bool function_name(const std::string_view name)
{
    const auto word = [](const std::string_view part) {
        return !part.empty() && std::ranges::all_of(part, [](const char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        });
    };
    const size_t dot = name.find('.');
    return dot != std::string_view::npos && word(name.substr(0, dot)) && word(name.substr(dot + 1));
}

bool number(const xr_string& text, float& value)
{
    char* end = nullptr;
    const float read = std::strtof(text.c_str(), &end);
    if (end == text.c_str() || *end || !std::isfinite(read))
        return false;
    value = read;
    return true;
}

xr_string unquoted(const xr_string& text)
{
    return text.size() > 1 && text.front() == '"' && text.back() == '"' ? text.substr(1, text.size() - 2) : text;
}

class Reading
{
public:
    Reading(const pcstr module, InterfaceRows& rows) : m_module(module), m_rows(rows) {}

    void Line(const IniRecord& record)
    {
        const xr_string name = xr_lowered(record.key);
        if (record.section == "item_menu")
            AddAct(record, name);
        else if (record.section == "boosters")
            AddBooster(record, name);
        else if (record.section == "inventory_places")
            AddPlace(record, name);
    }

    void Key(const IniRecord& record)
    {
        constexpr std::string_view act = "item_menu.", booster = "booster.", place = "inventory_place.";
        const std::string_view section = record.section;
        if (section.starts_with(act))
            Tell(record, Mine(m_rows.item_menu, section.substr(act.size())), &Reading::TellAct);
        else if (section.starts_with(booster))
            Tell(record, Mine(m_rows.boosters, section.substr(booster.size())), &Reading::TellBooster);
        else if (section.starts_with(place))
            Tell(record, Mine(m_rows.places, section.substr(place.size())), &Reading::TellPlace);
    }

private:
    void Refuse(const IniRecord& record, const pcstr why) const
    {
        Msg("! XMS: module [%s] mod.ltx [%s] %s = %s: %s", m_module, record.section.c_str(), record.key.c_str(),
            record.value.c_str(), why);
    }

    template <typename Row>
    Row* Mine(xr_vector<Row>& rows, const std::string_view name) const
    {
        const auto row = std::ranges::find_if(rows, [&](const Row& it) { return it.module == m_module && it.name == name; });
        return row == rows.end() ? nullptr : &*row;
    }

    template <typename Row>
    void Tell(const IniRecord& record, Row* row, bool (Reading::*tell)(const IniRecord&, const xr_string&, Row&))
    {
        if (!row)
            Refuse(record, "the table has no line of this name");
        else if (!(this->*tell)(record, xr_lowered(record.key), *row))
            Refuse(record, "there is no such key");
    }

    void AddAct(const IniRecord& record, const xr_string& name)
    {
        if (!plain_name(name))
            return Refuse(record, "a name is a-z, 0-9 and _");
        if (!function_name(record.value))
            return Refuse(record, "it takes <script>.<function>");
        if (Mine(m_rows.item_menu, name))
            return Refuse(record, "the name is taken, the first line stays");
        ItemMenuRow& row = m_rows.item_menu.emplace_back();
        row.module = m_module;
        row.name = name;
        row.action = record.value;
    }

    void AddBooster(const IniRecord& record, const xr_string& name)
    {
        if (!plain_name(name))
            return Refuse(record, "a name is a-z, 0-9 and _");
        if (const auto taken = std::ranges::find(m_rows.boosters, name, &BoosterRow::name); taken != m_rows.boosters.end())
            return Refuse(record, ("the name is taken by module [" + taken->module + "]").c_str());
        BoosterRow& row = m_rows.boosters.emplace_back();
        row.module = m_module;
        row.name = name;
        float seconds = row.seconds;
        if (!number(record.value, seconds))
            return Refuse(record, make_string("it is no number of seconds, %g stands", seconds).c_str());
        const Fvector2& limits = g_usual_booster->lasts_limits;
        row.seconds = std::clamp(seconds, limits.x, limits.y);
        if (row.seconds != seconds)
            Refuse(record, make_string("it is out of %g..%g, the nearer end stands", limits.x, limits.y).c_str());
    }

    void AddPlace(const IniRecord& record, const xr_string& name)
    {
        if (!plain_name(name))
            return Refuse(record, "a name is a-z, 0-9 and _");
        float slot = 0.f;
        if (!number(record.value, slot) || slot != std::floor(slot) || slot < 0.f || slot > float(PlaceRow::LastFree) ||
            (!PlaceRow::Free(u32(slot)) && !std::ranges::contains(PlaceRow::Hidden, u16(slot))))
            return Refuse(record, "it takes the number of a slot: 8, 10, 11 or 16..28");
        const auto taken = std::ranges::find_if(
            m_rows.places, [&](const PlaceRow& it) { return it.slot == u16(slot) || it.name == name; });
        if (taken != m_rows.places.end())
            return Refuse(record, ("the slot or the name is taken by module [" + taken->module + "]").c_str());
        PlaceRow& row = m_rows.places.emplace_back();
        row.module = m_module;
        row.name = name;
        row.slot = u16(slot);
    }

    bool TellFilter(const IniRecord& record, const xr_string& key, ThingFilter& what) const
    {
        if (key == "sections")
            what.sections = record.value;
        else if (key == "kinds")
        {
            what.kinds = record.value;
            if (const xr_string strange = what.StrangeKind(); !strange.empty())
                Refuse(record, ("there is no kind [" + strange + "]").c_str());
        }
        else
            return false;
        return true;
    }

    bool TellAct(const IniRecord& record, const xr_string& key, ItemMenuRow& row)
    {
        if (key == "caption")
            row.caption = unquoted(record.value);
        else if (key != "when")
            return TellFilter(record, key, row.what);
        else if (function_name(record.value))
            row.when = record.value;
        else
            Refuse(record, "it takes <script>.<function>");
        return true;
    }

    bool TellBooster(const IniRecord& record, const xr_string& key, BoosterRow& row)
    {
        if (key == "icon")
            row.icon = record.value;
        else if (key == "caption")
            row.caption = unquoted(record.value);
        else if (!key.starts_with("boost_"))
            return false;
        else if (float value = 0.f; number(record.value, value))
            row.gives.emplace_back(key, value);
        else
            Refuse(record, "it is no number");
        return true;
    }

    bool TellPlace(const IniRecord& record, const xr_string& key, PlaceRow& row)
    {
        if (PlaceRow::Free(row.slot))
            return TellFilter(record, key, row.what);
        if (key != "sections" && key != "kinds")
            return false;
        // Without the module the thing would stay in a slot nobody sees.
        Refuse(record, "a slot of the game takes only what is made for it");
        return true;
    }

    pcstr m_module;
    InterfaceRows& m_rows;
};
} // namespace

bool ThingFilter::Takes(const pcstr section, const pcstr kind) const
{
    if (!sections.empty() && first_word(sections, [section](const pcstr mask) { return MatchesMask(mask, section); }).empty())
        return false;
    return kinds.empty() || !first_word(kinds, [kind](const pcstr word) { return !xr_stricmp(word, kind); }).empty();
}

xr_string ThingFilter::StrangeKind() const
{
    return first_word(kinds, [](const pcstr word) { return !is_kind(word); });
}

void ReadInterfaceRows(const pcstr module, const std::span<const IniRecord> records, InterfaceRows& rows)
{
    Reading reading(module, rows);
    // A section may stand before the table it belongs to.
    for (const IniRecord& record : records)
        reading.Line(record);
    for (const IniRecord& record : records)
        reading.Key(record);
}

const InterfaceRows& Interface()
{
    // The modules are mounted once, before the game begins.
    static const InterfaceRows rows = [] {
        InterfaceRows read;
        for (const Module& module : Modules())
        {
            xr_vector<IniRecord> records;
            if (!module.disabled && ReadIniRecords((module.root + "mod.ltx").c_str(), records))
                ReadInterfaceRows(module.id.c_str(), records, read);
        }
        return read;
    }();
    return rows;
}
} // namespace XMS
