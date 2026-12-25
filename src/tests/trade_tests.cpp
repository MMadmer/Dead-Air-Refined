// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What things cost with those who trade: the lists of the original game's configs, and how a price is counted from them.
#include "xrGame/StdAfx.h"

#include "xrGame/base/character_info_defs.h"
#include "xrGame/base/trade_terms.h"

#include "check.h"

#include <format>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace
{
bool mount()
{
    if (!tests::mount_game(true))
        return false;
    tests::read_settings();
    return true;
}

struct Owner
{
    TradeTerms own;
    TradeLists& lists{own};

    explicit Owner(pcstr section) : own(shared_str(section)) {}
    explicit Owner(TradeLists& everybodys) : lists(everybodys) {}

    void read(bool buying, const CInifile& config, const shared_str& section)
    {
        (buying ? lists.buys : lists.sells) = TradeList::of(config.r_section(section).Data);
    }
    void set_default(bool buying, float friendly, float hostile) { (buying ? own.buys_for : own.sells_for) = {friendly, hostile}; }
    void exponent(bool buying, float value) { (buying ? own.buys_exponent : own.sells_exponent) = value; }
    bool enabled(bool buying, const shared_str& item) const { return own.find(buying, item) != nullptr; }

    u32 price(bool buying, const shared_str& item, float cost, float condition, bool drained, int attitude, float extra,
        std::optional<float> discount) const
    {
        const TradeFactors* factors = own.find(buying, item);
        const float share = factors ? attitude_share(*factors, attitude) : 0.0f;
        if (share == 0.0f)
            return 0;
        const float usual = pSettings->r_float("trade", "buy_condition_koeff");
        return trade_price(cost, drained ? 1.0f : condition_share(condition, own.exponent(buying, usual)), share, extra, discount);
    }
};

Owner everybody() { return Owner(everybodys_trade()); }
void forget_everybody() { forget_everybodys_trade(); }

// Everything the game sells: the sections with a price, in order.
std::vector<const CInifile::Sect*> goods()
{
    std::vector<const CInifile::Sect*> found;
    for (const CInifile::Sect* section : pSettings->sections())
    {
        if (pSettings->line_exist(section->Name, "cost") && pSettings->line_exist(section->Name, "inv_weight"))
            found.push_back(section);
    }
    std::ranges::sort(found, [](const auto* a, const auto* b) { return xr_strcmp(a->Name, b->Name) < 0; });
    return found;
}

u64 mixed(u64 hash, u64 value) { return (hash ^ value) * 1099511628211ull; }

} // namespace

TEST(trade, the_original_games_traders_ask_as_recorded)
{
    if (!mount())
        return;

    const auto items = goods();
    std::vector<float> costs;
    for (const auto* item : items)
        costs.push_back(float(pSettings->r_u32(item->Name, "cost")));
    constexpr float conditions[] = {0.f, 0.17f, 0.5f, 0.83f, 1.f};
    constexpr int attitudes[] = {-1000, 0, 700};

    FS_FileSet files;
    FS.file_list(files, "$game_config$", FS_ListFiles, "misc\\trade\\*.ltx");
    std::vector<std::string> names;
    for (const auto& file : files)
        names.push_back(file.name.c_str());
    std::ranges::sort(names);

    std::string text = std::format("{} goods, {} files\n", items.size(), names.size());
    for (const std::string& name : names)
    {
        string_path path;
        const CInifile config(FS.update_path(path, "$game_config$", name.c_str()), true, true, false);
        for (const CInifile::Sect* section : config.sections())
        {
            Owner owner("trade");
            owner.read(true, config, section->Name);
            owner.read(false, config, section->Name);
            int refused = 0;
            u64 hash = 14695981039346656037ull;
            for (size_t i = 0; i < items.size(); ++i)
            {
                const shared_str& item = items[i]->Name;
                refused += !owner.enabled(true, item);
                const float cost = costs[i];
                hash = mixed(hash, owner.price(true, item, cost, 0.9f, false, 0, 1.f, {}));
                hash = mixed(hash, owner.price(false, item, cost, 0.9f, false, 300, 1.f, {}));
            }
            text += std::format("{} [{}] {} refused, {:016x}\n", name, section->Name.c_str(), refused, hash);
        }
    }

    text += "\nwithout a list\n";
    const Owner owner("trade");
    for (size_t i = 0; i < items.size(); i += 7)
    {
        const shared_str& item = items[i]->Name;
        const float cost = costs[i];
        text += item.c_str();
        for (const float condition : conditions)
        {
            for (const int attitude : attitudes)
                text += std::format(" {}/{}", owner.price(true, item, cost, condition, false, attitude, 1.f, {}),
                    owner.price(false, item, cost, condition, false, attitude, 1.f, {}));
        }
        text += '\n';
    }
    tests::golden("trade/original.txt", text);
}

TEST(trade, a_price_is_counted_as_recorded)
{
    tests::set_settings("[trade]\nbuy_price_factor_hostile = 0.2\nbuy_price_factor_friendly = 0.6\nsell_price_factor_hostile = 3\n"
             "sell_price_factor_friendly = 1.5\nbuy_condition_koeff = 1.4\n[bread]\n[vodka]\n[gun]\n[kit]\n[map]\n[both]\n");
    const std::string list = "[his]\nbread = 0.5, 0.9\nvodka = 0.7\nkit\nmap = 0, 0\nboth = 0.4, 0.8\nunknown = 1, 1\n"
                             "[everybodys]\ngun\nboth\nmap = 9, 9\nvodka = 2, 2\n[wrong]\nbread = x, y\nvodka = 1, 2, 3\ngun = , 5\n";
    IReader file(const_cast<char*>(list.data()), list.size());
    const CInifile config(&file);

    std::string text;
    const auto show = [&](const char* what, const Owner& owner) {
        text += std::format("{}\n", what);
        for (const char* item : {"bread", "vodka", "gun", "kit", "map", "both"})
        {
            text += std::format("{:8}", item);
            for (const bool buying : {true, false})
            {
                text += owner.enabled(buying, item) ? " yes" : " no";
                for (const int attitude : {-1000, -400, 0, 1000, 5000, NO_GOODWILL})
                    text += std::format(" {}", owner.price(buying, item, 777.f, 0.6f, false, attitude, 1.f, {}));
            }
            text += '\n';
        }
    };

    Owner owner("trade");
    show("by his section", owner);
    owner.read(true, config, "his");
    owner.read(false, config, "his");
    show("with a list", owner);
    everybody().read(true, config, "everybodys");
    show("with everybody's list", owner);
    owner.set_default(true, 0.1f, 0.3f);
    owner.set_default(false, 1.f, 0.5f);
    show("with factors of a script", owner);
    owner.read(true, config, "wrong");
    show("with a wrong list", owner);

    text += "what a script says\n";
    for (const float exponent : {2.f, 0.f, -3.f, 0.01f})
    {
        owner.exponent(true, exponent);
        text += std::format("{} {}\n", owner.price(true, "bread", 5000.f, 0.4f, false, 0, 1.f, {}),
            owner.price(false, "bread", 5000.f, 0.4f, false, 0, 1.f, {}));
    }
    owner.exponent(false, 3.f);
    const Owner other("trade");
    for (const auto& [cost, condition, drained, extra, discount] : std::initializer_list<std::tuple<float, float, bool, float, std::optional<float>>>{
             {5000.f, 0.4f, true, 1.f, {}}, {5000.f, 0.4f, false, 1.37f, 0.83f}, {5000.f, 0.4f, false, 0.f, {}}, {0.f, 1.f, false, 1.f, {}},
             {3.e6f, 1.f, false, 5.f, {}}, {101.f, 1.f, false, 1.f, 0.f}, {16777217.f, 0.99f, false, 0.05f, 1.1f}})
        text += std::format("{} {} {} {}\n", owner.price(true, "bread", cost, condition, drained, 150, extra, discount),
            owner.price(false, "bread", cost, condition, drained, 150, extra, discount),
            other.price(true, "bread", cost, condition, drained, 150, extra, discount),
            other.price(false, "bread", cost, condition, drained, 150, extra, discount));
    tests::golden("trade/price.txt", text);
    forget_everybody();
}

TEST(trade, equal_lists_are_one)
{
    const std::string text = "[a]\nbread = 1, 2\nvodka\n[b]\nbread = 1, 2\nvodka\n[c]\nbread = 1, 2\nvodka = 1\n";
    IReader file(const_cast<char*>(text.data()), text.size());
    const CInifile config(&file);

    const TradeList::Ref list = TradeList::of(config.r_section("a").Data);
    CHECK(list == TradeList::of(config.r_section("b").Data));
    CHECK(list != TradeList::of(config.r_section("c").Data));
    CHECK(list->refuses("vodka") && !list->refuses("bread") && !list->refuses("gun"));
    CHECK(list->find("bread") && list->find("bread")->hostile == 2.0f && !list->find("vodka") && !list->find("gun"));

    // One who holds a list keeps it when everybody's are forgotten.
    TradeLists& everybodys = everybodys_trade();
    everybodys.shows = list;
    TradeTerms terms;
    CHECK(!terms.shows_item("vodka") && terms.shows_item("bread"));
    forget_everybodys_trade();
    CHECK(terms.shows_item("vodka"));
    terms.shows = list;
    CHECK(!terms.shows_item("vodka"));
    CHECK(list != TradeList::of(config.r_section("a").Data));
    forget_everybodys_trade();
}
