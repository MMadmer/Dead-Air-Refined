// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "xms_actions.h"

#include <algorithm>
#include <charconv>
#include <optional>

namespace XMS
{
namespace
{
constexpr size_t most_actions = 64; // of one module
constexpr size_t longest_value = 256;

// Made on first mention: the section of an action may come before or after its line. Null: there are too many.
ModuleAction* action_entry(xr_vector<ModuleAction>& actions, pcstr name, pcstr module)
{
    const auto it = std::ranges::find_if(actions, [name](const ModuleAction& a) { return !xr_stricmp(a.name.c_str(), name); });
    if (it != actions.end())
        return &*it;
    if (actions.size() == most_actions)
    {
        Msg("! XMS: module [%s] action [%s] left out - a module has up to %zu actions", module, name, most_actions);
        return nullptr;
    }
    ModuleAction& action = actions.emplace_back();
    action.name = name;
    return &action;
}

bool is_action_name(const std::string_view word)
{
    return !word.empty() &&
        std::ranges::all_of(word, [](const char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

bool is_lua_name(const std::string_view word)
{
    return !word.empty() && !(word[0] >= '0' && word[0] <= '9') && std::ranges::all_of(word, [](const char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    });
}

bool is_switched_on(const xr_string& value)
{
    return std::ranges::any_of(
        std::initializer_list<pcstr>{"true", "1", "yes", "on"}, [&](pcstr word) { return !xr_stricmp(value.c_str(), word); });
}

std::optional<u32> whole_number(const std::string_view text)
{
    u32 number{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc() || end != text.data() + text.size())
        return std::nullopt;
    return number;
}
} // namespace

xr_string ActionName(pcstr module, const ModuleAction& action) { return xr_string(module) + "." + action.name; }

void ReadActionLine(xr_vector<ModuleAction>& actions, pcstr key, pcstr value, pcstr module)
{
    ModuleAction* const action = action_entry(actions, key, module);
    if (!action)
        return;
    if (action->function.empty())
        action->function = value;
    else
        Msg("! XMS: module [%s] declares action [%s] twice - the first line stays", module, key);
}

void ReadActionKey(xr_vector<ModuleAction>& actions, pcstr name, pcstr key, const xr_string& value, pcstr module)
{
    ModuleAction* const action = action_entry(actions, name, module);
    if (!action)
        return;
    const auto is = [key](pcstr word) { return !xr_strcmp(key, word); };
    if (value.size() > longest_value)
        Msg("! XMS: module [%s] [action.%s] %s left out - a value has up to %zu bytes", module, name, key, longest_value);
    else if (is("caption"))
        action->caption = value;
    else if (is("hint"))
        action->hint = value;
    else if (is("group"))
        action->group = value;
    else if (is("key"))
        action->keys[0] = value;
    else if (is("key_alt"))
        action->keys[1] = value;
    else if (is("gamepad"))
        action->keys[2] = value;
    else if (is("release"))
        action->release = is_switched_on(value);
    else
        Msg("! XMS: module [%s] [action.%s]: there is no key [%s]", module, name, key);
}

void ReadQuickSlotsKey(QuickSlotsDecl& slots, pcstr key, pcstr value, pcstr module)
{
    const std::string_view name(key);
    if (name == "count")
    {
        const std::optional<u32> count = whole_number(value);
        if (count && *count > QuickSlotsDecl::Stock && *count <= QuickSlotsDecl::Most)
            slots.count = *count;
        else
            Msg("! XMS: module [%s] [quick_slots] count = %s left out - it is from %u to %u", module, value,
                QuickSlotsDecl::Stock + 1, QuickSlotsDecl::Most);
        return;
    }
    const bool of_pad = name.starts_with("gamepad_");
    if (of_pad || name.starts_with("key_"))
    {
        const std::optional<u32> slot = whole_number(name.substr(of_pad ? 8 : 4));
        if (slot && *slot > QuickSlotsDecl::Stock && *slot <= QuickSlotsDecl::Most)
        {
            (of_pad ? slots.pads : slots.keys)[*slot - 1] = value;
            return;
        }
    }
    Msg("! XMS: module [%s] [quick_slots]: there is no key [%s]", module, key);
}

bool NamesFunction(const std::string_view spec)
{
    const size_t dot = spec.find('.');
    return dot != spec.npos && spec.size() <= 128 && is_lua_name(spec.substr(0, dot)) && is_lua_name(spec.substr(dot + 1));
}

pcstr WhyRefused(pcstr module, const ModuleAction& action)
{
    if (!is_action_name(action.name))
        return "the name of an action is a-z, 0-9 and _ only";
    if (ActionName(module, action).size() > MostActionName)
        return "<module>.<name> has up to 63 bytes";
    if (action.function.empty())
        return "its [action.<name>] section has no line in [actions]";
    if (!NamesFunction(action.function))
        return "[actions] takes <script>.<function>";
    return nullptr;
}
} // namespace XMS
