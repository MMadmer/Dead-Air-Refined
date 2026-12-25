// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "base/trade_terms.h"
#include "base/character_info_defs.h"
#include "xrCommon/xr_map.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr u32 MOST_EXPENSIVE = 1000000;

TradeLists g_everybodys;

// The lists by a hash of their lines. The texts are the engine's shared strings: equal ones are one.
xr_multimap<u64, TradeList::Ref>& known_lists()
{
    static xr_multimap<u64, TradeList::Ref> lists;
    return lists;
}

u64 hash_of(TradeList::Lines lines)
{
    u64 hash = lines.size();
    for (const CInifile::Item& line : lines)
    {
        for (const shared_str* text : {&line.first, &line.second})
            hash = (hash ^ u64(text->_get())) * 0x9e3779b97f4a7c15ull ^ (hash >> 29);
    }
    return hash;
}
} // namespace

TradeList::TradeList(Lines lines) : m_lines(lines.begin(), lines.end())
{
    m_items.reserve(lines.size());
    for (const CInifile::Item& line : lines)
    {
        if (line.second.empty())
        {
            m_items.insert_or_assign(line.first, std::nullopt);
            continue;
        }
        string256 number;
        const float friendly = float(atof(_GetItem(line.second.c_str(), 0, number)));
        const bool is_pair = _GetItemCount(line.second.c_str()) >= 2;
        const float hostile = is_pair ? float(atof(_GetItem(line.second.c_str(), 1, number))) : friendly;
        m_items.insert_or_assign(line.first, TradeFactors{friendly, hostile});
    }
}

TradeList::Ref TradeList::of(Lines lines)
{
    const u64 hash = hash_of(lines);
    const auto [first, last] = known_lists().equal_range(hash);
    const auto known = std::find_if(first, last, [&](const auto& list) { return list.second->is_of(lines); });
    if (known != last)
        return known->second;
    return known_lists().emplace(hash, std::make_shared<const TradeList>(lines))->second;
}

bool TradeList::is_of(Lines lines) const
{
    return std::ranges::equal(m_lines, lines,
        [](const CInifile::Item& a, const CInifile::Item& b) { return a.first == b.first && a.second == b.second; });
}

bool TradeList::refuses(const shared_str& item) const
{
    const auto found = m_items.find(item);
    return found != m_items.end() && !found->second;
}

const TradeFactors* TradeList::find(const shared_str& item) const
{
    const auto found = m_items.find(item);
    return found != m_items.end() && found->second ? &*found->second : nullptr;
}

TradeLists& everybodys_trade() { return g_everybodys; }

void forget_everybodys_trade()
{
    g_everybodys = {};
    known_lists().clear();
}

// The keys name the one who trades: his `hostile` share is what a friend gets.
TradeTerms::TradeTerms(const shared_str& section)
    : buys_for{pSettings->r_float(section, "buy_price_factor_hostile"), pSettings->r_float(section, "buy_price_factor_friendly")},
      sells_for{pSettings->r_float(section, "sell_price_factor_hostile"), pSettings->r_float(section, "sell_price_factor_friendly")}
{
}

const TradeFactors* TradeTerms::find(bool buying, const shared_str& item) const
{
    const TradeList* own = (buying ? buys : sells).get();
    const TradeList* everybodys = (buying ? g_everybodys.buys : g_everybodys.sells).get();
    if ((own && own->refuses(item)) || (everybodys && everybodys->refuses(item)))
        return nullptr;

    const TradeFactors* factors = own ? own->find(item) : nullptr;
    if (!factors && everybodys)
        factors = everybodys->find(item);
    return factors ? factors : &(buying ? buys_for : sells_for);
}

bool TradeTerms::shows_item(const shared_str& item) const
{
    return !(shows && shows->refuses(item)) && !(g_everybodys.shows && g_everybodys.shows->refuses(item));
}

float TradeTerms::exponent(bool buying, float usual) const
{
    const std::optional<float>& own = buying ? buys_exponent : sells_exponent;
    if (!own)
        return usual;
    return *own > 0.0f ? *own : 0.75f;
}

float condition_share(float condition, float exponent)
{
    return std::clamp(std::pow(condition * 0.9f + 0.11f, exponent), 0.0f, 1.0f);
}

float attitude_share(const TradeFactors& factors, int attitude)
{
    const float liking = attitude == NO_GOODWILL ? 0.0f : std::clamp((float(attitude) + 1000.0f) / 2000.0f, 0.0f, 1.0f);
    const auto [friendly, hostile] = factors;
    const float share = friendly <= hostile ? friendly + (hostile - friendly) * (1.0f - liking) : hostile + (friendly - hostile) * liking;
    const auto [least, most] = std::minmax(friendly, hostile);
    return std::clamp(share, least, most);
}

u32 trade_price(float cost, float worn, float share, float extra, std::optional<float> discount)
{
    u32 price = u32(iFloor(cost * worn * share * extra));
    if (discount)
        price = u32(iFloor(float(price) * *discount));
    return std::clamp(price, 1u, MOST_EXPENSIVE);
}
