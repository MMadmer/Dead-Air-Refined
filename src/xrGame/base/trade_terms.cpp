// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "base/trade_terms.h"
#include "base/character_info_defs.h"
#include "xrCommon/xr_map.h"
#include "xrCore/Tuning.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace
{
// configs\engine\trade_prices.ltx.
struct PriceRules
{
    u32 most_expensive;
    float condition_exponent, worn_share, always_share;
    float friend_attitude;
    s32 scarce_price, plentiful_price;

    void Read(const Tuning::Section& in)
    {
        in(most_expensive, "most_expensive", 1);
        in(condition_exponent, "condition_exponent");
        in(worn_share, "worn_share");
        in(always_share, "always_share");
        in(friend_attitude, "friend_attitude", 1.0f);
        in(scarce_price, "scarce_price");
        in(plentiful_price, "plentiful_price");
    }
};
const Tuning::Table<PriceRules> g_prices{"engine_trade_prices"};

TradeLists g_everybodys;
std::unique_ptr<const TradeGoods> g_goods;
xr_vector<TradeDeal> g_deals;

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
    return *own > 0.0f ? *own : g_prices->condition_exponent;
}

float condition_share(float condition, float exponent)
{
    return std::clamp(std::pow(condition * g_prices->worn_share + g_prices->always_share, exponent), 0.0f, 1.0f);
}

float attitude_share(const TradeFactors& factors, int attitude)
{
    const float friendship = g_prices->friend_attitude;
    const float liking = attitude == NO_GOODWILL ? 0.0f : std::clamp((float(attitude) + friendship) / (2.0f * friendship), 0.0f, 1.0f);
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
    return std::clamp(price, 1u, g_prices->most_expensive);
}

xr_vector<TradeGoods::Condition> TradeGoods::conditions(const shared_str& row, pcstr line)
{
    xr_vector<Condition> found;
    if (!pSettings->line_exist(row.c_str(), line))
        return found;
    const pcstr text = pSettings->r_string(row, line);
    for (int i = 0, count = _GetItemCount(text); i < count; ++i)
    {
        string256 item;
        _GetItem(text, i, item);
        const pcstr sign = strpbrk(item, "<>");
        string256 key{};
        if (sign)
        {
            xr_strcpy(key, item);
            key[sign - item] = 0;
            _Trim(key);
        }
        if (*key)
            found.push_back({key, float(atof(sign + 1)), *sign == '<'});
        else if (*item)
            Msg("! [LIFE] [%s] %s: [%s] is not <key> > <number>", row.c_str(), line, item);
    }
    return found;
}

TradeGoods::TradeGoods(std::span<const shared_str> rows, s32 scarcest, s32 fullest) : m_scarcest(scarcest), m_fullest(fullest)
{
    m_rows.resize(std::min<size_t>(rows.size(), kinds));
    for (size_t i = 0; i < m_rows.size(); ++i)
    {
        Row& row = m_rows[i];
        row.price_most = g_prices->scarce_price;
        row.price_least = g_prices->plentiful_price;
        const shared_str& section = rows[i];
        if (!pSettings->section_exist(section) || !pSettings->line_exist(section.c_str(), "classes"))
        {
            Msg("! [LIFE] [%s] says no classes: its things are not told from others", section.c_str());
            continue;
        }
        const pcstr classes = pSettings->r_string(section, "classes");
        for (int item = 0, count = _GetItemCount(classes); item < count; ++item)
        {
            string256 name;
            if (*_GetItem(classes, item, name))
                row.classes.emplace_back(name);
        }
        row.any = conditions(section, "any");
        row.none = conditions(section, "none");
        row.price_most = READ_IF_EXISTS(pSettings, r_s32, section, "price_most", row.price_most);
        row.price_least = READ_IF_EXISTS(pSettings, r_s32, section, "price_least", row.price_least);
        row.kept_sold = READ_IF_EXISTS(pSettings, r_u32, section, "kept_sold", 0);
    }
}

bool TradeGoods::fits(const Row& row, const shared_str& section, const xr_string& of_class, bool whole_name)
{
    const bool named = std::ranges::any_of(row.classes, [&](const xr_string& name) {
        const bool prefix = name.back() == '*';
        if (prefix == whole_name)
            return false;
        return prefix ? 0 == strncmp(of_class.c_str(), name.c_str(), name.size() - 1) : of_class == name;
    });
    const auto holds = [&](const Condition& condition) {
        const float value = READ_IF_EXISTS(pSettings, r_float, section, condition.key.c_str(), 0.0f);
        return condition.less ? value < condition.bound : value > condition.bound;
    };
    return named && (row.any.empty() || std::ranges::any_of(row.any, holds)) && std::ranges::none_of(row.none, holds);
}

u8 TradeGoods::kind_of(const shared_str& section) const
{
    if (const auto known = m_kinds.find(section); known != m_kinds.end())
        return known->second;

    u8 kind = no_kind;
    if (pSettings->section_exist(section) && pSettings->line_exist(section.c_str(), "class"))
    {
        const xr_string of_class = pSettings->r_string(section, "class");
        for (const bool whole_name : {true, false})
            for (size_t i = 0; i < m_rows.size() && kind == no_kind; ++i)
                if (fits(m_rows[i], section, of_class, whole_name))
                    kind = u8(i);
    }
    m_kinds.insert_or_assign(section, kind);
    return kind;
}

u32 TradeGoods::price(u32 of_the_files, u8 kind, s32 index) const
{
    index = std::clamp(index, m_scarcest, m_fullest);
    if (kind >= m_rows.size() || index == usual)
        return of_the_files;
    const Row& row = m_rows[kind];
    const bool scarce = index < usual;
    const s32 steps = scarce ? usual - index : index - usual;
    const s32 end = scarce ? usual - m_scarcest : m_fullest - usual;
    const s64 share = usual + s64((scarce ? row.price_most : row.price_least) - usual) * steps / end;
    return u32(std::clamp<s64>(of_the_files * share / usual, 1, g_prices->most_expensive));
}

const TradeGoods* trade_goods() { return g_goods.get(); }
void set_trade_goods(std::unique_ptr<const TradeGoods> goods) { g_goods = std::move(goods); }

void note_deal(u16 trader, u8 kind, s64 worth)
{
    if (kind == TradeGoods::no_kind || !worth)
        return;
    const auto same = std::ranges::find_if(
        g_deals, [&](const TradeDeal& deal) { return deal.trader == trader && deal.kind == kind; });
    if (same != g_deals.end())
        same->worth += worth;
    else
        g_deals.push_back({trader, kind, worth});
}

xr_vector<TradeDeal> take_deals() { return std::exchange(g_deals, {}); }
