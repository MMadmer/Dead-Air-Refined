// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"

#include "xrEngine/AddedActions.h"

namespace AddedActions
{
namespace
{
struct Added
{
    string64 name{};
    game_action action{};
    Keys keys{};
    Look look;
};
std::array<Added, Most> s_added;
size_t s_count;
static_assert(sizeof(Added::name) == MostName + 1);

constexpr pcstr quick_use = "quick_use_";
static_assert(OwnQuickSlots == kQUICK_USE_4 - kQUICK_USE_1 + 1);
} // namespace

keyboard_key* KeyFor(const pcstr name, const size_t place)
{
    keyboard_key* const key = KeynameToPtr(name, true);
    if (!key)
        return nullptr;
    const bool of_pad = key->dik > XR_CONTROLLER_BUTTON_INVALID;
    const bool is_stick = key->dik == XR_CONTROLLER_AXIS_LEFT || key->dik == XR_CONTROLLER_AXIS_RIGHT;
    return of_pad == (place == bindtypes_count - 1) && !is_stick ? key : nullptr;
}

EGameActions Add(const pcstr name, const Keys& by_default, Look look)
{
    const size_t length = xr_strlen(name);
    if (!length || length > MostName || s_count == Most || ActionNameToPtr(name, true))
        return kNOTBINDED;

    Added& added = s_added[s_count];
    xr_strcpy(added.name, name);
    added.action = {added.name, static_cast<EGameActions>(FirstId + s_count)};
    added.keys = by_default;
    added.look = std::move(look);
    ++s_count;
    return added.action.id;
}

void Clear() { s_count = 0; }

size_t Count() { return s_count; }

game_action& At(const size_t index) { return s_added[index].action; }

const Keys& DefaultKeys(const size_t index) { return s_added[index].keys; }

const Look& LookOf(const size_t index) { return s_added[index].look; }

game_action* Find(const pcstr name)
{
    for (size_t i = 0; i < s_count; ++i)
    {
        if (!xr_stricmp(s_added[i].name, name))
            return &s_added[i].action;
    }
    return nullptr;
}
} // namespace AddedActions

EGameActions QuickUseAction(const size_t slot)
{
    if (slot < AddedActions::OwnQuickSlots)
        return static_cast<EGameActions>(kQUICK_USE_1 + slot);
    string32 name;
    xr_sprintf(name, "%s%zu", AddedActions::quick_use, slot + 1);
    const game_action* const action = AddedActions::Find(name);
    return action ? action->id : kNOTBINDED;
}

int QuickUseSlot(const EGameActions action)
{
    if (action >= kQUICK_USE_1 && action <= kQUICK_USE_4)
        return static_cast<int>(action - kQUICK_USE_1);
    const size_t index = size_t(action) - AddedActions::FirstId;
    if (index >= AddedActions::Count())
        return -1;
    const pcstr name = AddedActions::At(index).action_name;
    const size_t prefix = xr_strlen(AddedActions::quick_use);
    const int slot = strncmp(name, AddedActions::quick_use, prefix) ? 0 : atoi(name + prefix);
    return slot > 0 ? slot - 1 : -1;
}
