// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "ai/monsters/skills.h"
#include "ai/monsters/state_defs.h"

#include <algorithm>
#include <charconv>

namespace Skills
{
namespace
{
enum class Takes : u8
{
    nothing,
    number,
    state,
};

struct Known
{
    std::string_view name;
    Word word;
    Takes takes{Takes::nothing};
};

constexpr Known known_words[] = {
    {"controlled", Word::controlled},
    {"enemy", Word::enemy},
    {"enemy_is_actor", Word::enemy_is_actor},
    {"enemy_unseen", Word::enemy_unseen, Takes::number},
    {"enemy_nearer", Word::enemy_nearer, Takes::number},
    {"engaged", Word::engaged},
    {"afraid", Word::afraid},
    {"hit", Word::hit},
    {"hit_within", Word::hit_within, Takes::number},
    {"hears_interesting", Word::hears_interesting},
    {"hears_dangerous", Word::hears_dangerous},
    {"corpse", Word::corpse},
    {"despondent", Word::despondent},
    {"health_below", Word::health_below, Takes::number},
    {"at_home", Word::at_home},
    {"attacks_on_move", Word::attacks_on_move},
    {"runs_attack", Word::runs_attack},
    {"busy", Word::busy},
    {"drags", Word::drags},
    {"hides", Word::hides},
    {"scans", Word::scans},
    {"rest_ordered", Word::rest_ordered},
    {"follow_ordered", Word::follow_ordered},
    {"strolls", Word::strolls},
    {"chance", Word::chance, Takes::number},
    {"opening", Word::opening},
    {"after", Word::after, Takes::state},
    {"rested", Word::rested, Takes::number},
};

std::string_view trimmed(std::string_view text)
{
    constexpr std::string_view blank = " \t";
    const size_t first = text.find_first_not_of(blank);
    if (first == text.npos)
        return {};
    return text.substr(first, text.find_last_not_of(blank) - first + 1);
}

// Cuts the part before `separator` off the text.
std::string_view next(std::string_view& text, char separator)
{
    const size_t end = text.find(separator);
    const std::string_view part = trimmed(text.substr(0, end));
    text = end == text.npos ? std::string_view{} : trimmed(text.substr(end + 1));
    return part;
}

template <class Number>
bool number_of(std::string_view text, Number& number)
{
    const char* const end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(text.data(), end, number);
    return error == std::errc{} && stop == end;
}

xr_string sentence(pcstr before, std::string_view word, pcstr after)
{
    xr_string text = before;
    text.append(word).append(after);
    return text;
}

bool read_condition(std::string_view text, Condition& condition, xr_string& mistake)
{
    condition.wanted = !text.starts_with('!');
    if (!condition.wanted)
        text.remove_prefix(1);
    std::string_view rest = text;
    const std::string_view name = next(rest, ':');

    const auto found = std::ranges::find(known_words, name, &Known::name);
    if (found == std::end(known_words))
    {
        mistake = sentence("no such condition: \"", name, "\"");
        return false;
    }
    condition.word = found->word;
    switch (found->takes)
    {
    case Takes::nothing:
        if (rest.empty())
            return true;
        mistake = sentence("\"", name, "\" takes no value");
        return false;
    case Takes::number:
        if (number_of(rest, condition.value))
            return true;
        mistake = sentence("\"", name, "\" takes a number");
        return false;
    case Takes::state:
        condition.state = state_by_name(rest);
        if (condition.state != u32(eStateUnknown))
            return true;
        mistake = sentence("no such state: \"", rest, "\"");
        return false;
    }
    return false;
}
} // namespace

bool read(const Row& row, Skill& skill, xr_string& mistake)
{
    skill = {};
    skill.name = row.name;

    std::string_view rest = row.words ? row.words : "";
    if (!number_of(next(rest, ','), skill.priority))
    {
        mistake = "a row begins with its priority, a whole number";
        return false;
    }

    const std::string_view state = next(rest, ',');
    if (state != "none")
    {
        skill.state = state_by_name(state);
        if (skill.state == u32(eStateUnknown))
        {
            mistake = sentence("no such state: \"", state, "\"");
            return false;
        }
    }

    while (!rest.empty())
    {
        const std::string_view text = next(rest, ',');
        if (text == "until_done")
        {
            if (skill.until_done || state == "none")
            {
                mistake = "\"until_done\" stands once in a row, and in none with the state \"none\"";
                return false;
            }
            skill.until_done = true;
            continue;
        }
        Condition condition{};
        if (!read_condition(text, condition, mistake))
            return false;
        if (condition.word == Word::rested && !skill.until_done)
        {
            mistake = "\"rested\" counts from the end of a skill: it stands after \"until_done\"";
            return false;
        }
        (skill.until_done ? skill.to_begin : skill.always).push_back(condition);
    }
    return true;
}

void Choice::put(Skill&& skill)
{
    remove(skill.name.c_str());
    const auto place = std::ranges::upper_bound(m_skills, skill.priority, std::greater<>{}, &Skill::priority);
    m_skills.insert(place, std::move(skill));
}

void Choice::remove(std::string_view name)
{
    std::erase_if(m_skills, [name](const Skill& skill) { return name == skill.name.c_str(); });
}

void Choice::forget()
{
    for (Skill& skill : m_skills)
        skill.done_at = 0;
}

const Skill* Choice::choose(Chooser& chooser, u32 last, u32 now)
{
    for (Skill& skill : m_skills)
    {
        const auto met = [&](const Condition& condition) {
            bool holds;
            switch (condition.word)
            {
            case Word::opening: holds = last == u32(-1); break;
            case Word::after: holds = last == condition.state; break;
            case Word::rested: holds = !skill.done_at || skill.done_at + u32(condition.value) < now; break;
            default: holds = chooser.holds(condition.word, condition.value); break;
            }
            return holds == condition.wanted;
        };

        if (!std::ranges::all_of(skill.always, met))
            continue;
        if (!skill.until_done)
            return &skill;

        if (last == skill.state)
        {
            if (!chooser.done())
                return &skill;
            skill.done_at = now;
        }
        else if (std::ranges::all_of(skill.to_begin, met) && chooser.can_begin(skill.state))
            return &skill;
    }
    return nullptr;
}
} // namespace Skills
