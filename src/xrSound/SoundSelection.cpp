// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundSelection.h"

#include "xrCore/Tuning.h"

namespace SoundSelection
{
namespace
{
// configs\engine\sound_playing.ltx
struct SelectionData
{
    float has_voice;

    void Read(const Tuning::Section& in) { in(has_voice, "has_voice"); }
};
const Tuning::Table<SelectionData> g_sound_selection{"engine_sound_selection"};
} // namespace

size_t choose(xr_vector<Claim>& claims, size_t voices, const xr_vector<SoundLimit>& limits)
{
    const auto worth = [has_voice = g_sound_selection->has_voice](const Claim& claim) {
        return claim.importance * (claim.voiced ? has_voice : 1.f);
    };
    std::ranges::sort(claims, [&worth](const Claim& a, const Claim& b) {
        if (a.kept != b.kept)
            return a.kept;
        const float x = worth(a), y = worth(b);
        return x != y ? x > y : a.number < b.number;
    });

    std::array<u32, SoundMixTable::NONE> heard{};
    const auto rest = std::stable_partition(claims.begin(), claims.end(), [&](const Claim& claim) {
        return claim.limit >= limits.size() || heard[claim.limit]++ < limits[claim.limit].at_once;
    });
    return std::min(size_t(rest - claims.begin()), voices);
}
} // namespace SoundSelection
