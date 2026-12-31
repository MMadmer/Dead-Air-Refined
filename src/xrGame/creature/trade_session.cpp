// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch_script.h"

#include "creature/trade_session.h"
#include "base/trade_terms.h"

#include "player/Actor.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "object/Level.h"
#include "creature/ai/trader/ai_trader.h"
#include "xrEngine/game_object_space.h"
#include "object/relation_registry.h"
#include "object/script_game_object.h"
#include "base/xrMessages.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrScriptEngine/script_function.hpp"
#include "item/attachment_owner.h"
#include "item/item_container.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/inventory_item.h"
#include "base/character_definitions.h"

TradeSession::TradeSession(CInventoryOwner& trader, CInventoryOwner& customer)
    : m_trader(trader), m_customer(customer), m_usual_exponent(pSettings->r_float("trade", "buy_condition_koeff")),
      m_supply(trader.supply())
{
}

TradeSession::~TradeSession() = default;

float TradeSession::extra_of(CInventoryItem& item, float cost)
{
    const u16 id = item.object().ID();
    if (const auto known = m_answers.find(id);
        known != m_answers.end() && known->second.cost == cost && known->second.condition == item.GetCondition())
        return known->second.extra;

    static CScriptFunction<float> ask("trade_manager.get_extra_factor");
    if (!ask.find())
        return 1.0f;

    float extra = ask(item.object().lua_game_object(), m_trader.Character().barter);
    if (!std::isfinite(extra) || extra < 0.0f)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "trade_manager.get_extra_factor of [%s] is no share of a price: %f", item.object().cNameSect().c_str(), extra);
        extra = 1.0f;
    }
    m_answers.insert_or_assign(id, Answer{cost, item.GetCondition(), extra});
    return extra;
}

std::optional<float> TradeSession::discount(bool buying)
{
    static CScriptFunction<float> ask_selling("trade_manager.get_sell_discount");
    static CScriptFunction<float> ask_buying("trade_manager.get_buy_discount");
    CScriptFunction<float>& ask = buying ? ask_buying : ask_selling;
    if (!m_discounts[buying] && ask.find())
        m_discounts[buying] = ask(m_trader.object_id());
    return m_discounts[buying];
}

u32 TradeSession::price(CInventoryItem& item, bool buying)
{
    u32 sum = price_alone(item, buying);
    for (CInventoryItem* const inside : item_container::contents(item))
    {
        const u32 more = sum ? price(*inside, buying) : 0;
        if (!more)
            return 0;
        sum += more;
    }
    return sum;
}

u32 TradeSession::price_alone(CInventoryItem& item, bool buying)
{
    const TradeTerms& terms = m_trader.trade_terms();
    const TradeFactors* factors = terms.find(buying, item.object().cNameSect());
    if (!factors)
        return 0;
    const float share = attitude_share(*factors, RELATION_REGISTRY::GetAttitude(&m_trader, &m_customer));
    if (share == 0.0f)
        return 0;

    const float cost = float(item.OwnCost());
    const float worn =
        item.GetDrainCondition() ? 1.0f : condition_share(item.GetCondition(), terms.exponent(buying, m_usual_exponent));
    const u32 asked = trade_price(cost, worn, share, extra_of(item, cost), discount(buying));
    const TradeGoods* const goods = trade_goods();
    const u8 kind = goods ? goods->kind_of(item.object().cNameSect()) : TradeGoods::no_kind;
    return kind < m_supply.size() ? goods->price(asked, kind, m_supply[kind]) : asked;
}

pcstr TradeSession::refusal(const CInventoryItem& item) const
{
    const TradeTerms& terms = m_trader.trade_terms();
    const bool is_customers = item.m_pInventory && item.m_pInventory->GetOwner() == &m_customer;
    const auto against = [&](const CInventoryItem& thing) -> pcstr
    {
        if (!thing.CanTrade() || (is_customers && !terms.find(true, thing.object().cNameSect())))
            return "st_no_trade_tip_1";
        return thing.GetCondition() < terms.least_condition ? "st_no_trade_tip_2" : nullptr;
    };
    pcstr reason = against(item);
    if (!reason)
    {
        // What lies in a container goes with it.
        item_container::for_each_inside(
            item, [&](const CInventoryItem& inside) { return bool(reason = against(inside)); });
    }
    return reason;
}

void TradeSession::announce(u32 money_got, u32 money_given) const
{
    if (CAI_Trader* trader = smart_cast<CAI_Trader*>(&m_trader))
        if (const auto& listener = trader->callback(GameObject::eTradePerformTradeOperation))
            listener(money_got, money_given);
}

void TradeSession::transfer(CInventoryItem& item, bool buying, bool free)
{
    const u32 money = free ? 0 : price(item, buying);
    CInventoryOwner& seller = buying ? m_customer : m_trader;
    CInventoryOwner& buyer = buying ? m_trader : m_customer;
    seller.on_before_sell(&item);
    buyer.on_before_buy(&item);

    const u16 id = item.object().ID();
    Level().Post({GE_TRADE_SELL, seller.object_id(), GameEvent::Release{id}});
    seller.set_money(seller.get_money() + money, false);
    Level().Post({GE_TRADE_BUY, buyer.object_id(), GameEvent::Object{id}});
    buyer.set_money(buyer.get_money() - money, false);

    CInventoryOwner::mark_sold(id, buying);
    if (const TradeGoods* const goods = trade_goods())
    {
        const auto note = [&](const CInventoryItem& thing)
        {
            const s64 worth = s64(float(thing.OwnCost()) * thing.GetCondition());
            note_deal(m_trader.object_id(), goods->kind_of(thing.object().cNameSect()), buying ? worth : -worth);
            return false;
        };
        note(item);
        item_container::for_each_inside(item, note);
    }

    if (const auto& listener = Actor()->callback(GameObject::eTradeSellBuyItem))
        listener(item.object().lua_game_object(), buying, money, m_trader.cast_game_object()->lua_game_object());
}

void TradeSession::close_deal()
{
    for (CInventoryOwner* side : {&m_trader, &m_customer})
        side->set_money(side->get_money(), true);
}
