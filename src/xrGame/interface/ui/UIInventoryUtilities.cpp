#include "pch_script.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "xrUICore/Static/UIStaticItem.h"
#include "xrUICore/Static/UIStatic.h"
#include "object/Level.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "player/Actor.h"
#include "xrScriptEngine/script_engine.hpp"
#include "Include/xrRender/UIShader.h"
#include "interface/ui/UIPdaLayout.h"
#include "interface/ui/UIItemPicture.h"
#include "xrCore/Memory/Scratch.h"
#include "base/item_def.h"
#include "base/section_defs.h"
#include "xrEngine/IGame_Level.h"

#define BUY_MENU_TEXTURE "ui" DELIMITER "ui_mp_buy_menu"
#define EQUIPMENT_ICONS  "ui" DELIMITER "ui_icon_equipment"
#define CHAR_ICONS "ui" DELIMITER "ui_icons_npc"
#define MAP_ICONS "ui" DELIMITER "ui_icons_map"
#define MP_CHAR_ICONS "ui" DELIMITER "ui_models_multiplayer"

const LPCSTR relationsLtxSection = "game_relations";
const LPCSTR ratingField = "rating_names";
const LPCSTR reputationgField = "reputation_names";
const LPCSTR goodwillField = "goodwill_names";

namespace
{
float displayed_max_weight(CInventoryOwner* inventoryOwner)
{
    if (const CActor* actor = smart_cast<CActor*>(inventoryOwner))
        return actor->MaxWalkWeight();

    return inventoryOwner->MaxCarryWeight();
}
}

ui_shader* g_BuyMenuShader = nullptr;
ui_shader* g_EquipmentIconsShader = nullptr;
ui_shader* g_MPCharIconsShader = nullptr;
ui_shader* g_OutfitUpgradeIconsShader = nullptr;
ui_shader* g_WeaponUpgradeIconsShader = nullptr;
// Icon textures that item sections name themselves (icons_texture), one shader per texture.
xr_map<shared_str, ui_shader*> g_ItemIconsShaders;

using CharInfoStringID = std::pair<CHARACTER_RANK_VALUE, shared_str>;
using CharInfoStrings = xr_map<CHARACTER_RANK_VALUE, shared_str>;

CharInfoStrings* charInfoReputationStrings = nullptr;
CharInfoStrings* charInfoRankStrings = nullptr;
CharInfoStrings* charInfoGoodwillStrings = nullptr;

void InventoryUtilities::CreateShaders()
{
    // All needed shaders will be created on demand
    ItemPicture::ReadSections();
}

void InventoryUtilities::DestroyShaders()
{
    xr_delete(g_BuyMenuShader);
    xr_delete(g_EquipmentIconsShader);
    xr_delete(g_MPCharIconsShader);
    xr_delete(g_OutfitUpgradeIconsShader);
    xr_delete(g_WeaponUpgradeIconsShader);
    for (auto& [texture, shader] : g_ItemIconsShaders)
        xr_delete(shader);
    g_ItemIconsShaders.clear();
    CUIPdaLayout::DestroyShader();
}

const ui_shader& InventoryUtilities::GetBuyMenuShader()
{
    if (!g_BuyMenuShader)
    {
        g_BuyMenuShader = xr_new<ui_shader>();
        (*g_BuyMenuShader)->create("hud" DELIMITER "default", BUY_MENU_TEXTURE);
    }

    return *g_BuyMenuShader;
}

const ui_shader& InventoryUtilities::GetEquipmentIconsShader()
{
    if (!g_EquipmentIconsShader)
    {
        g_EquipmentIconsShader = xr_new<ui_shader>();
        (*g_EquipmentIconsShader)->create("hud" DELIMITER "default", EQUIPMENT_ICONS);
    }

    return *g_EquipmentIconsShader;
}

const ui_shader& InventoryUtilities::GetItemIconsShader(const shared_str& section)
{
    const shared_str& texture = item_defs()[section].icon.texture;
    if (!texture.size())
        return GetEquipmentIconsShader();

    ui_shader*& shader = g_ItemIconsShaders[texture];
    if (!shader)
    {
        shader = xr_new<ui_shader>();
        (*shader)->create("hud" DELIMITER "default", texture.c_str());
    }
    return *shader;
}

const ui_shader& InventoryUtilities::GetMPCharIconsShader()
{
    if (!g_MPCharIconsShader)
    {
        g_MPCharIconsShader = xr_new<ui_shader>();
        (*g_MPCharIconsShader)->create("hud" DELIMITER "default", MP_CHAR_ICONS);
    }

    return *g_MPCharIconsShader;
}

const ui_shader& InventoryUtilities::GetOutfitUpgradeIconsShader()
{
    if (!g_OutfitUpgradeIconsShader)
    {
        g_OutfitUpgradeIconsShader = xr_new<ui_shader>();
        (*g_OutfitUpgradeIconsShader)->create("hud" DELIMITER "default", "ui" DELIMITER "ui_actor_armor");
    }

    return *g_OutfitUpgradeIconsShader;
}

const ui_shader& InventoryUtilities::GetWeaponUpgradeIconsShader()
{
    if (!g_WeaponUpgradeIconsShader)
    {
        g_WeaponUpgradeIconsShader = xr_new<ui_shader>();
        (*g_WeaponUpgradeIconsShader)->create("hud" DELIMITER "default", "ui" DELIMITER "ui_actor_weapons");
    }

    return *g_WeaponUpgradeIconsShader;
}

//////////////////////////////////////////////////////////////////////////

shared_str InventoryUtilities::GetGameDateAsString(EDatePrecision datePrec, char dateSeparator, bool numericMonth)
{
    return GetDateAsString(Level().GetGameTime(), datePrec, dateSeparator, numericMonth);
}

//////////////////////////////////////////////////////////////////////////

shared_str InventoryUtilities::GetGameTimeAsString(ETimePrecision timePrec, char timeSeparator, bool full_mode)
{
    return GetTimeAsString(Level().GetGameTime(), timePrec, timeSeparator, full_mode);
}

shared_str InventoryUtilities::GetTimeAndDateAsString(ALife::_TIME_ID time)
{
    string256 buf;
    LPCSTR time_str = GetTimeAsString(time, etpTimeToMinutes).c_str();
    LPCSTR date_str = GetDateAsString(time, edpDateToDay).c_str();
    strconcat(sizeof(buf), buf, time_str, ", ", date_str);
    return buf;
}

shared_str InventoryUtilities::Get_GameTimeAndDate_AsString()
{
    return GetTimeAndDateAsString(Level().GetGameTime());
}

//////////////////////////////////////////////////////////////////////////

void InventoryUtilities::UpdateWeight(CUIStatic& wnd, CInventoryOwner* pInvOwner, bool withPrefix /*= false*/)
{
    R_ASSERT(pInvOwner);
    string128 buf;

    const float total = pInvOwner->inventory().TotalWeight();
    const float max = displayed_max_weight(pInvOwner);

    string16 cl;

    if (total > max)
        xr_strcpy(cl, "%c[red]");
    else
        xr_strcpy(cl, "%c[UI_orange]");

    string32 prefix;

    if (withPrefix)
        xr_sprintf(prefix, "%%c[default]%s ", StringTable().translate("ui_inv_weight").c_str());
    else
        xr_strcpy(prefix, "");

    xr_sprintf(buf, "%s%s%3.1f %s/%5.1f", prefix, cl, total, "%c[UI_orange]", max);
    wnd.SetText(buf);
}

//////////////////////////////////////////////////////////////////////////

float InventoryUtilities::DisplayedMaxWeight(CInventoryOwner* pInvOwner) { return displayed_max_weight(pInvOwner); }

void InventoryUtilities::UpdateWeightStr(CUIStatic& wnd, CUIStatic& wnd_max, CInventoryOwner* pInvOwner)
{
    R_ASSERT(pInvOwner);
    string128 buf;

    const float total = pInvOwner->inventory().TotalWeight();
    const float max = displayed_max_weight(pInvOwner);

    const shared_str kg_str = StringTable().translate("st_kg");
    xr_sprintf(buf, "%.1f %s", total, kg_str.c_str());
    wnd.SetText(buf);

    xr_sprintf(buf, "(max %.1f %s)", max, kg_str.c_str());
    wnd_max.SetText(buf);
}

//////////////////////////////////////////////////////////////////////////

void LoadStrings(CharInfoStrings* container, LPCSTR section, LPCSTR field)
{
    R_ASSERT(container);

    LPCSTR cfgRecord = pSettings->r_string(section, field);
    u32 count = _GetItemCount(cfgRecord);
    R_ASSERT3(count % 2, "there're must be an odd number of elements", field);
    string64 singleThreshold;
    memset(singleThreshold, 0, sizeof(singleThreshold));
    int upBoundThreshold = 0;
    CharInfoStringID id;

    for (u32 k = 0; k < count; k += 2)
    {
        _GetItem(cfgRecord, k, singleThreshold);
        id.second = singleThreshold;

        _GetItem(cfgRecord, k + 1, singleThreshold);
        if (k + 1 != count)
            scan(singleThreshold, upBoundThreshold);
        else
            upBoundThreshold += 1;

        id.first = upBoundThreshold;

        container->insert(id);
    }
}

//////////////////////////////////////////////////////////////////////////

void InitCharacterInfoStrings()
{
    if (charInfoReputationStrings && charInfoRankStrings)
        return;

    if (!charInfoReputationStrings)
    {
        // Create string->Id DB
        charInfoReputationStrings = xr_new<CharInfoStrings>();
        // Reputation
        LoadStrings(charInfoReputationStrings, relationsLtxSection, reputationgField);
    }

    if (!charInfoRankStrings)
    {
        // Create string->Id DB
        charInfoRankStrings = xr_new<CharInfoStrings>();
        // Ranks
        LoadStrings(charInfoRankStrings, relationsLtxSection, ratingField);
    }

    if (!charInfoGoodwillStrings)
    {
        // Create string->Id DB
        charInfoGoodwillStrings = xr_new<CharInfoStrings>();
        // Goodwills
        LoadStrings(charInfoGoodwillStrings, relationsLtxSection, goodwillField);
    }
}

//////////////////////////////////////////////////////////////////////////

void InventoryUtilities::ClearCharacterInfoStrings()
{
    xr_delete(charInfoReputationStrings);
    xr_delete(charInfoRankStrings);
    xr_delete(charInfoGoodwillStrings);
}

//////////////////////////////////////////////////////////////////////////

LPCSTR InventoryUtilities::GetRankAsText(CHARACTER_RANK_VALUE rankID)
{
    InitCharacterInfoStrings();
    CharInfoStrings::const_iterator cit = charInfoRankStrings->upper_bound(rankID);
    if (charInfoRankStrings->end() == cit)
        return charInfoRankStrings->rbegin()->second.c_str();
    return cit->second.c_str();
}

//////////////////////////////////////////////////////////////////////////

LPCSTR InventoryUtilities::GetReputationAsText(CHARACTER_REPUTATION_VALUE rankID)
{
    InitCharacterInfoStrings();

    CharInfoStrings::const_iterator cit = charInfoReputationStrings->upper_bound(rankID);
    if (charInfoReputationStrings->end() == cit)
        return charInfoReputationStrings->rbegin()->second.c_str();

    return cit->second.c_str();
}

//////////////////////////////////////////////////////////////////////////

LPCSTR InventoryUtilities::GetGoodwillAsText(CHARACTER_GOODWILL goodwill)
{
    InitCharacterInfoStrings();

    CharInfoStrings::const_iterator cit = charInfoGoodwillStrings->upper_bound(goodwill);
    if (charInfoGoodwillStrings->end() == cit)
        return charInfoGoodwillStrings->rbegin()->second.c_str();

    return cit->second.c_str();
}

//////////////////////////////////////////////////////////////////////////
// специальная функция для передачи info_portions при нажатии кнопок UI
// (для tutorial)
void InventoryUtilities::SendInfoToActor(LPCSTR info_id)
{
    CActor* actor = smart_cast<CActor*>(Level().CurrentEntity());
    if (actor)
    {
        actor->TransferInfo(info_id, true);
    }
}

void InventoryUtilities::SendInfoToLuaScripts(shared_str info)
{
    if (info == shared_str("ui_talk_show"))
    {
        int mode = 10; // now Menu is Talk Dialog (show)
        luabind::functor<void> funct;
        if (GEnv.ScriptEngine->functor("pda.actor_menu_mode", funct))
            funct(mode);
    }
    if (info == shared_str("ui_talk_hide"))
    {
        int mode = 11; // Talk Dialog hide
        luabind::functor<void> funct;
        if (GEnv.ScriptEngine->functor("pda.actor_menu_mode", funct))
            funct(mode);
    }
}
// XXX: interpolate color (enemy..neutral..friend)<->(red..gray..lime)
u32 InventoryUtilities::GetGoodwillColor(CHARACTER_GOODWILL gw)
{
    u32 res = 0xffc0c0c0;
    if (gw == NEUTRAL_GOODWILL)
    {
        res = 0xffc0c0c0;
    }
    else if (gw > 1000)
    {
        res = 0xff00ff00;
    }
    else if (gw < -1000)
    {
        res = 0xffff0000;
    }
    return res;
}

u32 InventoryUtilities::GetReputationColor(CHARACTER_REPUTATION_VALUE rv)
{
    u32 res = 0xffc0c0c0;
    if (rv == NEUTAL_REPUTATION)
    {
        res = 0xffc0c0c0;
    }
    else if (rv > 50)
    {
        res = 0xff00ff00;
    }
    else if (rv < -50)
    {
        res = 0xffff0000;
    }
    return res;
}

u32 InventoryUtilities::GetRelationColor(ALife::ERelationType relation)
{
    switch (relation)
    {
    case ALife::eRelationTypeFriend: return 0xff00ff00;
    case ALife::eRelationTypeEnemy:
    case ALife::eRelationTypeWorstEnemy: return 0xffff0000;
    default: return 0xffc0c0c0;
    }
}
