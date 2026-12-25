// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/alife_space.h"

// The ids of the story objects by the names that game.ltx gives them, as the scripts have them in `story_ids`.
using StoryIds = xr_vector<std::pair<shared_str, int>>;
extern StoryIds story_ids;
extern StoryIds spawn_story_ids;

// INVALID_STORY_ID for a name that is not there.
ALife::_STORY_ID story_id_of(const shared_str& name);
