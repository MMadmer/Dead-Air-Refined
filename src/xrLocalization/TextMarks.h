// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The keys a text names: $$ACTION_<name>$$ becomes a mark of the action (TextSigns.h), and whoever draws the text asks for
// the key it is on.
#pragma once

#include "xrCommon/xr_string.h"
#include "xrCore/xrstring.h"

#include <optional>

namespace Localization
{
// The id of the action of a name; none: there is no such action. The engine, which knows the actions, gives it.
using ActionOfName = std::optional<u32> (*)(pcstr name);
void know_actions(ActionOfName action_of_name);

// `id` names the string in the log. A name of no action stays as it is written.
shared_str with_marks(xr_string text, pcstr id);
} // namespace Localization
