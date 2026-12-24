#include "pch_script.h"
#include "trade.h"
#include "Actor.h"
#include "ai/stalker/ai_stalker.h"
#include "ai/trader/ai_trader.h"
#include "Artefact.h"
#include "Inventory.h"
#include "xrMessages.h"
#include "character_info.h"
#include "relation_registry.h"
#include "Level.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrScriptEngine/script_function.hpp"
#include "script_game_object.h"
#include "game_object_space.h"
#include "trade_parameters.h"

bool CTrade::CanTrade()
{
    CEntity* pEntity;

    m_nearest.clear();
    Level().ObjectSpace.GetNearest(m_nearest, pThis.base->Position(), 2.f, nullptr);
    if (!m_nearest.empty())
    {
        for (u32 i = 0, n = m_nearest.size(); i < n; ++i)
        {
            // Может ли объект торговать
            pEntity = smart_cast<CEntity*>(m_nearest[i]);
            if (pEntity && !pEntity->g_Alive())
                return false;
            if (SetPartner(pEntity))
                break;
        }
    }

    if (!pPartner.base)
        return false;

    // Объект рядом
    float dist = pPartner.base->Position().distance_to(pThis.base->Position());
    if (dist < 0.5f || dist > 4.5f)
    {
        RemovePartner();
        return false;
    }

    // Объект смотрит на меня
    float yaw, pitch;
    float yaw2, pitch2;

    pThis.base->Direction().getHP(yaw, pitch);
    pPartner.base->Direction().getHP(yaw2, pitch2);
    yaw = angle_normalize(yaw);
    yaw2 = angle_normalize(yaw2);

    float Res = rad2deg(_abs(yaw - yaw2) < PI ? _abs(yaw - yaw2) : PI_MUL_2 - _abs(yaw - yaw2));
    if (Res < 165.f || Res > 195.f)
    {
        RemovePartner();
        return false;
    }

    return true;
}

void CTrade::TransferItem(CInventoryItem* pItem, bool bBuying, bool bFree /*= false*/)
{
    // сумма сделки учитывая ценовой коэффициент
    // актер цену не говорит никогда, все делают за него
    u32 dwTransferMoney = GetItemPrice(pItem, bBuying, bFree);

    if (bBuying)
    {
        pPartner.inv_owner->on_before_sell(pItem);
        pThis.inv_owner->on_before_buy(pItem);
    }
    else
    {
        pThis.inv_owner->on_before_sell(pItem);
        pPartner.inv_owner->on_before_buy(pItem);
    }

    CGameObject* O1 = smart_cast<CGameObject*>(pPartner.inv_owner);
    CGameObject* O2 = smart_cast<CGameObject*>(pThis.inv_owner);

    if (!bBuying)
        std::swap(O1, O2);

    Level().Post({ GE_TRADE_SELL, O1->ID(), GameEvent::Release{ pItem->object().ID() } });

    if (bBuying)
        pPartner.inv_owner->set_money(pPartner.inv_owner->get_money() + dwTransferMoney, false);
    else
        pThis.inv_owner->set_money(pThis.inv_owner->get_money() + dwTransferMoney, false);

    // взять у партнера
    Level().Post({ GE_TRADE_BUY, O2->ID(), GameEvent::Object{ pItem->object().ID() } });

    if (bBuying)
        pThis.inv_owner->set_money(pThis.inv_owner->get_money() - dwTransferMoney, false);
    else
        pPartner.inv_owner->set_money(pPartner.inv_owner->get_money() - dwTransferMoney, false);

    CAI_Trader* pTrader = nullptr;

    if (pThis.type == TT_TRADER && bBuying)
    {
        CArtefact* pArtefact = smart_cast<CArtefact*>(pItem);
        if (pArtefact)
        {
            pTrader = smart_cast<CAI_Trader*>(pThis.base);
            m_bNeedToUpdateArtefactTasks |= pTrader->BuyArtefact(pArtefact);
        }
    }

    if ((pPartner.type == TT_ACTOR) || (pThis.type == TT_ACTOR))
    {
        bool bDir = (pThis.type != TT_ACTOR) && bBuying;
        if (const auto& listener = Actor()->callback(GameObject::eTradeSellBuyItem))
            listener(pItem->object().lua_game_object(), bDir, dwTransferMoney,
                (pThis.type == TT_ACTOR ? pPartner.inv_owner->cast_game_object() : pThis.inv_owner->cast_game_object())->lua_game_object());
    }
}

CInventory& CTrade::GetTradeInv(SInventoryOwner owner)
{
    R_ASSERT(TT_NONE != owner.type);

    return owner.inv_owner->inventory();
}

CTrade* CTrade::GetPartnerTrade() { return pPartner.inv_owner->GetTrade(); }
CInventory* CTrade::GetPartnerInventory() { return &GetTradeInv(pPartner); }
CInventoryOwner* CTrade::GetPartner() { return pPartner.inv_owner; }
u32 CTrade::GetItemPrice(PIItem pItem, bool b_buying, bool bFree /*= false*/)
{
    if (bFree)
        return 0;

    CArtefact* pArtefact = smart_cast<CArtefact*>(pItem);

    // computing base_cost
    float base_cost;
    if (pArtefact && (pThis.type == TT_ACTOR) && (pPartner.type == TT_TRADER))
    {
        CAI_Trader* pTrader = smart_cast<CAI_Trader*>(pPartner.inv_owner);
        VERIFY(pTrader);
        base_cost = (float)pTrader->ArtefactPrice(pArtefact);
    }
    else
        base_cost = (float)pItem->Cost();

    // computing condition factor
    // for "dead" weapon we use 10% from base cost, for "good" weapon we use full base cost
    const float default_condition_power = pSettings->r_float("trade", "buy_condition_koeff");
    const float condition_power =
        pThis.inv_owner->trade_parameters().item_condition_exponent(b_buying, default_condition_power);
    float condition_factor = powf(pItem->GetCondition() * 0.9f + 0.11f, condition_power);
    clamp(condition_factor, 0.0f, 1.0f);
    if (pItem->GetDrainCondition())
        condition_factor = 1.0f;

    // computing relation factor
    float relation_factor;

    const CHARACTER_GOODWILL attitude = RELATION_REGISTRY().GetAttitude(pThis.inv_owner, pPartner.inv_owner);

    if (NO_GOODWILL == attitude)
        relation_factor = 0.f;
    else
        relation_factor = float(attitude + 1000.f) / 2000.f;

    clamp(relation_factor, 0.f, 1.f);

    bool buying = true;
    bool is_actor = pThis.type == TT_ACTOR || pPartner.type == TT_ACTOR;
    if (is_actor)
    {
        buying = b_buying;
    }
    else
    {
        // rare case
        // _partner = &pPartner;
    }

    // computing action factor
    const CTradeFactors* p_trade_factors;

    if (buying)
    {
        if (!pThis.inv_owner->trade_parameters().enabled(CTradeParameters::action_buy(nullptr), pItem->object().cNameSect()))
            return 0;
        p_trade_factors =
            &pThis.inv_owner->trade_parameters().factors(CTradeParameters::action_buy(nullptr), pItem->object().cNameSect());
    }
    else
    {
        if (!pThis.inv_owner->trade_parameters().enabled(CTradeParameters::action_sell(nullptr), pItem->object().cNameSect()))
            return 0;
        p_trade_factors =
            &pThis.inv_owner->trade_parameters().factors(CTradeParameters::action_sell(nullptr), pItem->object().cNameSect());
    }
    const CTradeFactors& trade_factors = *p_trade_factors;

    float action_factor;
    if (trade_factors.friend_factor() <= trade_factors.enemy_factor())
        action_factor = trade_factors.friend_factor() +
            (trade_factors.enemy_factor() - trade_factors.friend_factor()) * (1.f - relation_factor);
    else
        action_factor = trade_factors.enemy_factor() +
            (trade_factors.friend_factor() - trade_factors.enemy_factor()) * relation_factor;

    clamp(action_factor, _min(trade_factors.enemy_factor(), trade_factors.friend_factor()),
        _max(trade_factors.enemy_factor(), trade_factors.friend_factor()));

	if (action_factor == 0)
		return 0;

    // computing deficit_factor
    // float deficit_factor = partner.inv_owner->deficit_factor(pItem->object().cNameSect());
    constexpr float deficit_factor = 1.f;

    float extra_factor = 1.0f;
    static CScriptFunction<float> extra_factor_callback("trade_manager.get_extra_factor");
    if (extra_factor_callback.find())
    {
        CGameObject* item_object = pItem->cast_game_object();
        VERIFY(item_object);
        extra_factor = extra_factor_callback(
            item_object->lua_game_object(), pThis.inv_owner->SpecificCharacter().barter_mode());
        R_ASSERT2(std::isfinite(extra_factor) && extra_factor >= 0.0f,
            "trade_manager.get_extra_factor must return a finite non-negative value");
    }

    // total price calculation
    u32 result = iFloor(base_cost * condition_factor * action_factor * deficit_factor * extra_factor);

    // use some script discounts
    static CScriptFunction<float> buy_discount("trade_manager.get_buy_discount");
    static CScriptFunction<float> sell_discount("trade_manager.get_sell_discount");
    CScriptFunction<float>& discount = b_buying ? buy_discount : sell_discount;
    if (discount.find())
        result = iFloor(result * discount(smart_cast<const CGameObject*>(pThis.inv_owner)->ID()));

    clamp<u32>(result, 1, 1000000);
    return (result);
}
