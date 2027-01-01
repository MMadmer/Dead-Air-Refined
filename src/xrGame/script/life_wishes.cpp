// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"
#include "script/life_wishes.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace LifeWishes
{
namespace
{
using life::none;
using life::none8;

bool same_matter(const Wish& a, const Wish& b)
{
    return a.owner == b.owner && a.faction == b.faction && a.company == b.company && a.outing == b.outing &&
        a.place == b.place;
}
} // namespace

xr_string Enter(xr_vector<Wish>& all, Wish wish, const double now)
{
    if (wish.owner.empty())
        return "a wish needs an owner, the name it is withdrawn by";
    if (wish.outing.empty() && wish.place.empty())
        return "`outing`, `place` or both are needed: what is wished";
    if (!std::isfinite(wish.weight))
        return std::format("`weight` is a number, {} to {}", lightest(), heaviest()).c_str();
    if (!std::isfinite(wish.ends) || wish.ends <= now)
        return "`ends` is needed, a moment to come by xms.life.now()";
    wish.weight = std::clamp(wish.weight, lightest(), heaviest());
    wish.ends = std::min(wish.ends, now + longest());

    std::erase_if(all, [&](const Wish& before) { return before.ends <= now || same_matter(before, wish); });
    if (all.size() >= g_bounds->of_all)
        return std::format("{} wishes at once are the most there may be", g_bounds->of_all).c_str();
    if (std::ranges::count(all, wish.owner, &Wish::owner) >= std::ptrdiff_t(g_bounds->of_one))
        return std::format("{} wishes at once are the most an owner may have", g_bounds->of_one).c_str();
    all.push_back(std::move(wish));
    return {};
}

bool Withdraw(xr_vector<Wish>& all, const xr_string& owner)
{
    return std::erase_if(all, [&](const Wish& wish) { return wish.owner == owner; }) != 0;
}

xr_vector<life::Wish> Numbers(const xr_vector<Wish>& all, const life::Rules& rules, const life::Map& map,
    const double now, const life::Time moment)
{
    xr_vector<life::Wish> numbers;
    numbers.reserve(all.size());
    for (const Wish& wish : all)
    {
        life::Wish told;
        told.company = wish.company;
        if (!wish.faction.empty())
            told.community = rules.community_named(wish.faction.c_str());
        if (!wish.outing.empty())
        {
            const auto row = std::ranges::find(rules.outings, wish.outing, &life::Outing::name);
            told.outing = row == rules.outings.end() ? none8 : u8(row - rules.outings.begin());
        }
        if (!wish.place.empty())
            told.place = map.place_named(wish.place.c_str());
        if (wish.ends <= now || (!wish.faction.empty() && told.community == none8) ||
            (!wish.outing.empty() && told.outing == none8) || (!wish.place.empty() && told.place == none))
            continue;
        told.weight = s32(std::lround(wish.weight * life::whole));
        told.until = moment + life::Time(std::ceil(std::min(wish.ends - now, longest())));
        numbers.push_back(told);
    }
    return numbers;
}
} // namespace LifeWishes
