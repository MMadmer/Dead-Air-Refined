#include "pch_script.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "xrScriptEngine/script_engine.hpp"
#include "Include/xrRender/UIShader.h"
#include "interface/sources/ItemsSource.h"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Tuning.h"
#include "base/factions.h"
#include "base/item_def.h"
#include "base/section_defs.h"
#include "object/relation_registry.h"
#include "xrEngine/IGame_Level.h"

namespace
{
struct AttitudeColours
{
    u32 good, bad, neutral;
    int reputation_good, reputation_bad;
    void Read(const Tuning::Section& in)
    {
        const auto colour = [&in](u32& value, const pcstr key)
        {
            std::array<u32, 3> parts{};
            in(parts, key, 0, 255);
            value = color_rgba(parts[0], parts[1], parts[2], 255);
        };
        colour(good, "good");
        colour(bad, "bad");
        colour(neutral, "neutral");
        in(reputation_good, "reputation_good");
        in(reputation_bad, "reputation_bad");
    }
};
const Tuning::Table<AttitudeColours> g_colours{"engine_attitude_colours"};

// The words for the steps of a rating. The row names one for each step, with the number at which it ends behind it. On which
// step a value stands the rating itself says; the numbers count in a row that has another count of steps.
class RatingWords
{
    struct Step
    {
        shared_str word;
        int ends;
    };
    xr_vector<Step> m_steps;

public:
    explicit RatingWords(const pcstr field)
    {
        const pcstr row = pSettings->r_string("game_relations", field);
        const int count = _GetItemCount(row);
        R_ASSERT3(count % 2, "there're must be an odd number of elements", field);
        for (int i = 0; i < count; i += 2)
        {
            string64 word, ends;
            _GetItem(row, i, word);
            m_steps.push_back({word, i + 1 < count ? atoi(_GetItem(row, i + 1, ends)) : 0});
        }
    }

    pcstr Of(const int step, const int steps, const int value) const
    {
        if (steps == int(m_steps.size()))
            return m_steps[step].word.c_str();
        size_t own = 0;
        while (own + 1 < m_steps.size() && value >= m_steps[own].ends)
            ++own;
        return m_steps[own].word.c_str();
    }
};

std::unique_ptr<const RatingWords> s_rank_words, s_reputation_words, s_goodwill_words;

const RatingWords& words_of(std::unique_ptr<const RatingWords>& words, const pcstr field)
{
    if (!words)
        words = std::make_unique<const RatingWords>(field);
    return *words;
}

pcstr word_of(const RatingWords& words, const RelationTable& rating, const int value)
{
    return words.Of(rating.step(value), rating.size(), value);
}
} // namespace

void InventoryUtilities::CreateShaders()
{
    // All needed shaders will be created on demand
    sources::read_item_pictures();
}

void InventoryUtilities::DestroyShaders()
{
    ui::icons::Drop();
}

const ui_shader& InventoryUtilities::GetEquipmentIconsShader() { return ui::icons::Of(ui::icons::g_sheets->things); }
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

void InventoryUtilities::ClearCharacterInfoStrings()
{
    s_rank_words.reset();
    s_reputation_words.reset();
    s_goodwill_words.reset();
}

LPCSTR InventoryUtilities::GetRankAsText(CHARACTER_RANK_VALUE rankID)
{
    return word_of(words_of(s_rank_words, "rating_names"), factions().ranks, rankID);
}

LPCSTR InventoryUtilities::GetReputationAsText(CHARACTER_REPUTATION_VALUE rankID)
{
    return word_of(words_of(s_reputation_words, "reputation_names"), factions().reputations, rankID);
}

LPCSTR InventoryUtilities::GetGoodwillAsText(CHARACTER_GOODWILL goodwill)
{
    const ALife::ERelationType relation = RELATION_REGISTRY::TypeOf(goodwill);
    const int place = relation == ALife::eRelationTypeEnemy ? 0 : relation == ALife::eRelationTypeFriend ? 2 : 1;
    return words_of(s_goodwill_words, "goodwill_names").Of(place, 3, goodwill);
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
    switch (RELATION_REGISTRY::TypeOf(gw))
    {
    case ALife::eRelationTypeFriend: return g_colours->good;
    case ALife::eRelationTypeEnemy: return g_colours->bad;
    default: return g_colours->neutral;
    }
}

u32 InventoryUtilities::GetReputationColor(CHARACTER_REPUTATION_VALUE rv)
{
    if (rv == NEUTAL_REPUTATION)
        return g_colours->neutral;
    return rv > g_colours->reputation_good ? g_colours->good :
        rv < g_colours->reputation_bad     ? g_colours->bad :
                                             g_colours->neutral;
}

