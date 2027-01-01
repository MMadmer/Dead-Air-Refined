#include "pch_script.h"
#include "player/Actor.h"
#include "xrCore/Tuning.h"
#include "object/Level.h"
#include "player/PhraseDialog.h"
#include "object/relation_registry.h"
#include "object/script_game_object.h"
#include "alife/alife_registry_wrappers.h"
#include "level/map_manager.h"
#include "xrEngine/game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "level/encyclopedia_article.h"
#include "level/GametaskManager.h"
#include "alife/InfoPortion.h"
#include "item/Inventory.h"
#include "item/CustomDetector.h"
#include "xrXms/xms_core.h"
#include "xrScriptEngine/script_engine.hpp"
#include "alife/alife_registry_wrapper.h"
#include "base/definitions.h"
#include "alife/encyclopedia_article_defs.h"
#include "object/Entity.h"
#include "object/entity_alive.h"
#include "alife/game_news.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "base/known_infos.h"
#include "player/PhraseDialogManager.h"
#include "object/Screen.h"
#include "object/dialog_definitions.h"
#include "base/alife_space.h"
#include "base/character_definitions.h"
#include "base/inventory_space.h"
#include "xrUICore/Windows/UIWindow.h"

namespace
{
// configs\engine\dialogs.ltx
struct UsualDialogsData
{
    shared_str gives_back;

    void Read(const Tuning::Section& in) { in(gives_back, "gives_back"); }
};
const Tuning::Table<UsualDialogsData> g_usual_dialogs{"engine_dialogs"};

// XMS/NQ: quest topics for this partner. Lua `xms.dialogs_for(partner, actor)`
// returns an array of dialog ids; nothing here runs unless a module is mounted
// AND the runtime defined the function (raw lookups - no autoload, no logs).
void xms_dialogs_for(CGameObject* partner, CGameObject* actor, xr_vector<shared_str>& out)
{
    if (!XMS::Active() || !partner || !actor || !GEnv.ScriptEngine)
        return;
    lua_State* L = GEnv.ScriptEngine->lua();
    lua_pushstring(L, "xms");
    lua_rawget(L, LUA_GLOBALSINDEX);
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        return;
    }
    lua_pushstring(L, "dialogs_for");
    lua_rawget(L, -2);
    if (!lua_isfunction(L, -1))
    {
        lua_pop(L, 2);
        return;
    }
    luabind::functor<luabind::object> dialogs_for(luabind::object(luabind::from_stack(L, -1)));
    lua_pop(L, 2);

    // a broken runtime is reported once, not on every talk (the Lua error
    // itself is printed by the script engine's pcall handler)
    static bool reported = false;
    const auto report_once = [](pcstr what)
    {
        if (reported)
            return;
        reported = true;
        Msg("! XMS: xms.dialogs_for failed (%s); further failures are not logged", what);
    };
    try
    {
        const luabind::object ids = dialogs_for(partner->lua_game_object(), actor->lua_game_object());
        if (luabind::type(ids) != LUA_TTABLE)
            return;
        for (int i = 1;; ++i)
        {
            const luabind::object id = ids[i];
            if (luabind::type(id) != LUA_TSTRING)
                break;
            out.emplace_back(luabind::object_cast<pcstr>(id));
        }
    }
    catch (luabind::error&)
    {
        report_once("Lua error");
    }
    catch (std::exception& e)
    {
        report_once(e.what());
    }
}
} // namespace

void CActor::LearnArticles(const InfoDefinition& info) const
{
    if (!info.outdated_articles.empty())
    {
        std::erase_if(encyclopedia_registry->registry().objects(), [&info](const ARTICLE_DATA& known) {
            return std::ranges::find(info.outdated_articles, known.article_id) != info.outdated_articles.end();
        });
    }

    for (const shared_str& id : info.articles)
    {
        const ArticleDefinition* const article = learn_article(encyclopedia_registry->registry().objects(), id);
        if (!article)
            continue;
        if (const auto& listener = callback(GameObject::eArticleInfo))
            listener(lua_game_object(), article->group.c_str(), article->name.c_str(), int(article->type));
    }
}

void CActor::AddGameNews(GAME_NEWS_DATA&& news_data, const bool shown)
{
    // Assign timestamp before passing the news to UI
    news_data.receive_time = Level().GetGameTime();

    if (shown)
    {
        screen::show_news(news_data);
        m_last_news_shown = Device.dwTimeGlobal;
    }

    game_news_registry->registry().objects().Add(std::move(news_data));
}

void CActor::ClearGameNews()
{
    game_news_registry->registry().objects().Clear();
    m_defferedMessages.clear();
}

bool CActor::OnReceiveInfo(shared_str info_id) const
{
    if (!CInventoryOwner::OnReceiveInfo(info_id))
        return false;

    if (const InfoDefinition* info = info_definitions().find(info_id))
    {
        LearnArticles(*info);
        for (const shared_str& task : info->tasks)
            Level().GameTaskManager().GiveGameTaskToActor(task, 0);
    }

    if (const auto& listener = callback(GameObject::eInventoryInfo))
        listener(lua_game_object(), info_id.c_str());

    if (!screen::exists())
        return false;
    screen::refresh_questions();

    return true;
}

void CActor::OnDisableInfo(shared_str info_id) const
{
    CInventoryOwner::OnDisableInfo(info_id);

    screen::refresh_questions();
}

void CActor::ReceivePhrase(DIALOG_SHARED_PTR& phrase_dialog)
{
    if (!screen::exists())
        return;
    screen::refresh_questions();

    CPhraseDialogManager::ReceivePhrase(phrase_dialog);
}

void CActor::UpdateAvailableDialogs(CPhraseDialogManager* partner)
{
    m_AvailableDialogs.clear();
    m_CheckedDialogs.clear();

    if (const KnownInfos* known_infos = GetKnownInfos())
    {
        // the precondition of a dialog may give and take infos
        xr_vector<const InfoDefinition*> opening;
        for (const shared_str& info_id : *known_infos)
        {
            const InfoDefinition* const info = info_definitions().find(info_id);
            if (info && !info->dialogs.empty())
                opening.push_back(info);
        }
        for (const InfoDefinition* info : opening)
        {
            for (const shared_str& dialog : info->dialogs)
                AddAvailableDialog(dialog, partner);
        }
    }

    //добавить актерский диалог собеседника
    CInventoryOwner* pInvOwnerPartner = smart_cast<CInventoryOwner*>(partner);
    VERIFY(pInvOwnerPartner);

    for (const shared_str& dialog : pInvOwnerPartner->Character().actor_dialogs)
        AddAvailableDialog(dialog, partner);

    // Who has taken a thing to mend gives it back, be the topic among his own or not; its condition knows who has.
    if (const shared_str& kept_things = g_usual_dialogs->gives_back; dialog_definitions().find(kept_things))
        AddAvailableDialog(kept_things, partner);

    // XMS/NQ quest topics of this partner
    xr_vector<shared_str> xms_ids;
    xms_dialogs_for(smart_cast<CGameObject*>(partner), this, xms_ids);
    for (const shared_str& id : xms_ids)
        AddAvailableDialog(id, partner);

    CPhraseDialogManager::UpdateAvailableDialogs(partner);
}

void CActor::RunTalkDialog(CInventoryOwner* talk_partner, bool disable_break)
{
    //предложить поговорить с нами
    if (talk_partner->OfferTalk(this))
    {
        StartTalk(talk_partner);

        screen::hide_top_dialog();
        screen::start_talk(talk_partner->bDisableBreakDialog);
    }
}

void CActor::StartTalk(CInventoryOwner* talk_partner)
{
    PIItem det_active = inventory().ItemFromSlot(DETECTOR_SLOT);
    if (det_active)
    {
        CCustomDetector* det = smart_cast<CCustomDetector*>(det_active);
        det->HideDetector(true);
    }

    VERIFY(smart_cast<CGameObject*>(talk_partner));
    CInventoryOwner::StartTalk(talk_partner);
}

void CActor::NewPdaContact(CInventoryOwner* pInvOwner)
{
    auto entityAlive = smart_cast<CEntityAlive*>(pInvOwner);
    const bool isAlive = !!entityAlive->g_Alive();
    const bool isMonster = entityAlive->cast_base_monster(); // no sound for monsters
    screen::show_contacts(isAlive && !isMonster);

}

void CActor::LostPdaContact(CInventoryOwner* pInvOwner)
{
    CGameObject* GO = smart_cast<CGameObject*>(pInvOwner);
    if (GO)
    {
        for (u32 t = ALife::eRelationTypeFriend; t < ALife::eRelationTypeLast; ++t)
        {
            auto tt = static_cast<ALife::ERelationType>(t);
            Level().MapManager().RemoveMapLocation(RELATION_REGISTRY().GetSpotName(tt), GO->ID());
        }
        Level().MapManager().RemoveMapLocation(RELATION_REGISTRY().GetDeadSpotName(), GO->ID());
    };
}

void CActor::AddGameNews_deffered(GAME_NEWS_DATA&& news_data, u32 delay)
{
    m_defferedMessages.emplace_back(SDefNewsMsg{ std::move(news_data), Device.dwTimeGlobal + delay });
    std::sort(m_defferedMessages.begin(), m_defferedMessages.end());
}

void CActor::UpdateDefferedMessages()
{
    while (!m_defferedMessages.empty())
    {
        auto& [news_data, time] = m_defferedMessages.back();
        if (time <= Device.dwTimeGlobal)
        {
            AddGameNews(std::move(news_data));
            m_defferedMessages.pop_back();
        }
        else
            break;
    }
}
