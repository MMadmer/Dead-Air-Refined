// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/trade_terms.h"
#include "xrCommon/xr_hash_map.h"

#include <array>
#include <optional>

class CInventoryOwner;
class CInventoryItem;

// Trade with one person for as long as its window is open: what he gives and asks for things, and the deal itself.
class TradeSession
{
public:
    TradeSession(CInventoryOwner& trader, CInventoryOwner& customer);
    ~TradeSession();

    CInventoryOwner& trader() const { return m_trader; }

    // What the trader gives for a thing of the customer (`buying`) or asks for one of his own, all that lies in it
    // counted by terms of its own. 0 for what he does not deal in, a container with such a thing among them.
    u32 price(CInventoryItem& item, bool buying);
    // Why the thing has no price: the name of a text, or null when it has one.
    pcstr refusal(const CInventoryItem& item) const;
    // The scripts have a say in a price. Each is asked once about a thing, until this is called or the thing changes.
    void ask_again() { m_answers.clear(), m_discounts.fill(std::nullopt); }

    // The scripts of a trader hear of the money of a deal before it is made.
    void announce(u32 money_got, u32 money_given) const;
    void transfer(CInventoryItem& item, bool buying, bool free);
    // The money of both reaches the server.
    void close_deal();

private:
    struct Answer
    {
        float cost, condition;
        float extra;
    };

    u32 price_alone(CInventoryItem& item, bool buying);
    float extra_of(CInventoryItem& item, float cost);
    std::optional<float> discount(bool buying);

    CInventoryOwner& m_trader;
    CInventoryOwner& m_customer;
    float m_usual_exponent;
    xr_flat_hash_map<u16, Answer> m_answers;
    std::array<std::optional<float>, 2> m_discounts;
    TradeGoods::Supply m_supply; // of the trader's base, as it was when the window opened
};
