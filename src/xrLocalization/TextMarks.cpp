// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "TextMarks.h"

#include "TextSigns.h"

namespace
{
Localization::ActionOfName s_action_of_name;
} // namespace

namespace Localization
{
void know_actions(const ActionOfName action_of_name) { s_action_of_name = action_of_name; }

shared_str with_marks(xr_string text, const pcstr id)
{
    constexpr std::string_view begins = "$$ACTION_", ends = "$$";

    std::erase_if(text, [](const char c)
    {
        VERIFY2(c != GAME_ACTION_MARK, "Using of escape symbol is not allowed in localization.");
        return c == GAME_ACTION_MARK;
    });

    for (size_t at = 0; (at = text.find(begins, at)) != text.npos;)
    {
        const size_t name = at + begins.size();
        const size_t end = text.find(ends, name);
        if (end == text.npos)
        {
            Msg("! String [%s]: %s has no closing %s", id ? id : "", begins.data(), ends.data());
            break;
        }
        const auto action = s_action_of_name ? s_action_of_name(text.substr(name, end - name).c_str()) : std::nullopt;
        if (action)
        {
            const auto mark = ActionMark(*action);
            text.replace(at, end + ends.size() - at, mark.data());
            at += mark.size() - 1;
        }
        else
            at = end + ends.size();
    }
    return shared_str{text.c_str()};
}
} // namespace Localization
