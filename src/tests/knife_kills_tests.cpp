// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The kills with a knife: the table the game is given, and which of them is chosen.
#include "xrCore/xrCore.h"

#include "xrGame/player/KnifeKills.h"
#include "check.h"

#include <set>

namespace
{
using Side = KnifeKill::Side;
using Man = KnifeKill::Man;

constexpr Side sides[] = {Side::Behind, Side::Front, Side::Left, Side::Right};
constexpr Man men[] = {Man::Calm, Man::Alert, Man::Low};
} // namespace

TEST(knife_kills, table_has_a_choice_for_every_man)
{
    const CInifile table(GRIZZLY_TESTS_FOLDER
        "/../../packaging/dead-air-x64/compatibility/gamedata/configs/items/items/items_anm_knife_kills.ltx");
    KnifeKills kills;
    kills.Load(table);
    CHECK(kills);
    size_t all = 0;
    for (const Side side : sides)
    {
        for (const Man man : men)
        {
            std::set<const KnifeKill*> seen;
            const KnifeKill* last = nullptr;
            for (int i = 0; i < 64; ++i)
            {
                const xr_vector<const KnifeKill*> fit = kills.Choose(side, man, float(i * 7 % 64) / 63.f);
                CHECK(fit.size() >= 2);
                CHECK(std::set<const KnifeKill*>(fit.begin(), fit.end()).size() == fit.size());
                CHECK(std::ranges::all_of(fit, [&](const KnifeKill* kill) { return kill->Fits(side, man); }));
                CHECK(fit.front() != last);
                last = fit.front();
                kills.Played(*last);
                seen.insert(last);
            }
            CHECK(seen.size() >= 2);
            all += seen.size();
        }
    }
    CHECK(all == size_t(_GetItemCount(table.r_string("knife_kills", "kills"))));
}

TEST(knife_kills, side_is_where_the_player_is)
{
    const Fvector ahead{0.f, 0.f, 1.f};
    CHECK(KnifeKill::SideOf(ahead, {0.f, 0.f, 1.f}) == Side::Behind);
    CHECK(KnifeKill::SideOf(ahead, {0.1f, 0.f, -1.f}) == Side::Front);
    CHECK(KnifeKill::SideOf(ahead, {1.f, 0.f, 0.2f}) == Side::Left);
    CHECK(KnifeKill::SideOf(ahead, {-1.f, 0.f, 0.2f}) == Side::Right);
}
