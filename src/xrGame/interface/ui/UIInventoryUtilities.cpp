#include "pch_script.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "xrScriptEngine/script_engine.hpp"
#include "Include/xrRender/UIShader.h"
#include "interface/sources/ItemsSource.h"
#include "xrCore/Memory/Scratch.h"
#include "base/item_def.h"
#include "base/section_defs.h"
#include "xrEngine/IGame_Level.h"

const LPCSTR relationsLtxSection = "game_relations";
const LPCSTR ratingField = "rating_names";
const LPCSTR reputationgField = "reputation_names";
const LPCSTR goodwillField = "goodwill_names";

using CharInfoStringID = std::pair<CHARACTER_RANK_VALUE, shared_str>;
using CharInfoStrings = xr_map<CHARACTER_RANK_VALUE, shared_str>;

CharInfoStrings* charInfoReputationStrings = nullptr;
CharInfoStrings* charInfoRankStrings = nullptr;
CharInfoStrings* charInfoGoodwillStrings = nullptr;

void InventoryUtilities::CreateShaders()
{
    // All needed shaders will be created on demand
    sources::read_item_pictures();
}

void InventoryUtilities::DestroyShaders()
{
    ui::icons::Drop();
}

const ui_shader& InventoryUtilities::GetEquipmentIconsShader() { return ui::icons::Of(ui::icons::Equipment); }
const ui_shader& InventoryUtilities::GetItemIconsShader(const shared_str& section)
{
    return ui::icons::Of(item_defs()[section].icon.texture);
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

