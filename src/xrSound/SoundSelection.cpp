// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "SoundSelection.h"

#include "xrServerEntities/ai_sounds.h"

namespace SoundSelection
{
Kind kind_of(u32 game_type)
{
    const auto is = [game_type](u32 type) { return (game_type & type) == type; };
    return is(SOUND_TYPE_WORLD_OBJECT_COLLIDING) ? Kind::Debris : is(SOUND_TYPE_MONSTER_STEP) ? Kind::Step : Kind::Any;
}

size_t choose(xr_vector<Claim>& claims, size_t voices)
{
    const auto worth = [](const Claim& claim) { return claim.importance * (claim.voiced ? VOICED : 1.f); };
    std::ranges::sort(claims, [&worth](const Claim& a, const Claim& b) {
        if (a.kept != b.kept)
            return a.kept;
        const float x = worth(a), y = worth(b);
        return x != y ? x > y : a.number < b.number;
    });

    u32 heard[u32(Kind::Count)]{};
    const auto rest = std::stable_partition(claims.begin(), claims.end(), [&heard](const Claim& claim) {
        return heard[u32(claim.kind)]++ < MOST[u32(claim.kind)];
    });
    return std::min(size_t(rest - claims.begin()), voices);
}
} // namespace SoundSelection
