// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundSelection.h"

namespace SoundSelection
{
size_t choose(xr_vector<Claim>& claims, size_t voices, const xr_vector<SoundLimit>& limits)
{
    const auto worth = [](const Claim& claim) { return claim.importance * (claim.voiced ? VOICED : 1.f); };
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
