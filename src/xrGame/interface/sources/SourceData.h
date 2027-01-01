// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The data of configs\engine that several sources ask, and the words an enumeration is written in there.
#pragma once

#include "xrCore/Tuning.h"

#include <array>
#include <optional>

namespace sources
{
// item_windows.ltx
struct ItemWindows
{
    float as_new;
    u32 hand_patience;
    shared_str body_bone, head_bone;
    xr_vector<shared_str> better_low, better_high;
    void Read(const Tuning::Section& in)
    {
        in(as_new, "as_new");
        in(hand_patience, "hand_patience");
        in(body_bone, "body_bone");
        in(head_bone, "head_bone");
        in(better_low, "better_low");
        in(better_high, "better_high");
    }
};
inline const Tuning::Table<ItemWindows> g_item_windows{"engine_item_windows"};

// level_map.ltx
struct LevelPicture
{
    shared_str texture;
    Fvector4 bounds;
    void Read(const Tuning::Section& in)
    {
        in(texture, "texture");
        in(bounds, "bounds");
    }
};
inline const Tuning::Table<LevelPicture> g_level_picture{"engine_level_picture"};

// The enumerator a word stands for, by its place in `words`; of a word that is not there the log tells.
template <typename E, size_t N>
std::optional<E> enumerator(const Tuning::Section& in, const pcstr key, const shared_str& word, const std::array<pcstr, N>& words)
{
    for (size_t i = 0; i < N; ++i)
        if (!xr_strcmp(word, words[i]))
            return E(i);
    Msg("! [%s] %s: '%s' is not a word known here", in.name().c_str(), key, word.size() ? word.c_str() : "");
    return std::nullopt;
}
} // namespace sources
