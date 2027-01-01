// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What only the scripts of a page know (who follows the player and on what orders, which articles are open) is asked of
// functions of ui_pda_relations_tab, ui_pda_contacts_tab and ui_pda_encyclopedia_tab.

#include "StdAfx.h"
#include "interface/sources/PdaPeople.h"

#include "base/factions.h"
#include "object/relation_registry.h"
#include "player/Actor.h"
#include "xrCore/Tuning.h"
#include "xrLocalization/StringTable.h"
#include "xrInterface/Model/PdaPages.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrUICore/XML/UITextureMaster.h"

namespace
{
struct PeoplePages
{
    u32 relations_every, companions_every, contacts_every, articles_every;
    void Read(const Tuning::Section& in)
    {
        in(relations_every, "relations_every");
        in(companions_every, "companions_every");
        in(contacts_every, "contacts_every");
        in(articles_every, "articles_every");
    }
};
const Tuning::Table<PeoplePages> g_pages{"engine_pda_pages"};

// When a source last wrote; 0: it has to write now.
struct PeoplePace
{
    const u32 PeoplePages::*pause;
    u32 when{};

    bool Due()
    {
        if (when && Device.dwTimeContinual - when < (*g_pages).*pause)
            return false;
        when = _max(Device.dwTimeContinual, 1u);
        return true;
    }
};

template <class Result, class... Args>
Result ask_page(const pcstr name, Result otherwise, Args... args)
{
    luabind::functor<Result> function;
    return GEnv.ScriptEngine->functor(name, function) ? Result(function(Args(args)...)) : otherwise;
}

template <class... Args>
void tell_page(const pcstr name, Args... args)
{
    luabind::functor<void> function;
    if (GEnv.ScriptEngine->functor(name, function))
        function(Args(args)...);
}

// ---- the relations
ui::FactionView::Cell cell_of(const int goodwill)
{
    const ALife::ERelationType relation = RELATION_REGISTRY::TypeOf(goodwill);
    return {goodwill,
        relation == ALife::eRelationTypeFriend    ? ui::Attitude::Friend :
            relation == ALife::eRelationTypeEnemy ? ui::Attitude::Enemy :
                                                    ui::Attitude::Neutral};
}

PeoplePace relations_pace{&PeoplePages::relations_every}, companions_pace{&PeoplePages::companions_every};

void write_relations_of_factions()
{
    const RelationTable& communities = factions().communities;
    xr_vector<ui::FactionView> views;
    for (int i = 1;; ++i)
    {
        const shared_str id = ask_page<pcstr>("ui_pda_relations_tab.get_faction", "", i);
        if (!id.size())
            break;
        views.push_back({id, StringTable().translate(id), sources::sign_of_faction(id)});
    }
    const int own = Actor()->Community();
    for (ui::FactionView& row : views)
    {
        const int faction = communities.find(row.id);
        row.player = cell_of(RELATION_REGISTRY::GetCommunityGoodwill(faction, Actor()->ID()) +
            RELATION_REGISTRY::GetCommunityRelation(own, faction));
        row.others.reserve(views.size());
        for (const ui::FactionView& column : views)
        {
            if (&row == &column)
            {
                row.others.push_back({});
                continue;
            }
            // Scripts change what a faction thinks of the player's side of another one.
            string64 side;
            strconcat(side, "actor_", column.id.c_str());
            row.others.push_back(cell_of(RELATION_REGISTRY::GetCommunityRelation(faction, communities.find(side))));
        }
    }
    ui::relations().factions.Set(std::move(views));
}

constexpr pcstr order_names[ui::OrderKinds] = {"move", "distance", "combat", "stealth", "gather", "loot"};

void write_companions()
{
    const int count = ask_page<int>("ui_pda_relations_tab.find_companions", 0);
    xr_vector<ui::CompanionView> views;
    views.reserve(count);
    for (int i = 1; i <= count; ++i)
    {
        const auto number = [i](const pcstr what) {
            return ask_page<int>("ui_pda_relations_tab.companion_number", 0, i, what);
        };
        ui::CompanionView view;
        view.id = u16(number("id"));
        view.squad = u32(number("squad"));
        view.leader = number("leader") != 0;
        if (const int health = number("health"); health >= 0)
            view.health = health;
        if (const int metres = number("metres"); metres >= 0)
            view.metres = metres;
        view.level = StringTable().translate(ask_page<pcstr>("ui_pda_relations_tab.companion_level", "", i));
        for (size_t order = 0; order < ui::OrderKinds; ++order)
            view.orders[order] = u8(number(order_names[order]));
        view.may_go = number("may_go") != 0;
        view.may_travel = number("may_travel") != 0;
        view.stalkers = number("stalkers_killed");
        view.mutants = number("mutants_killed");
        view.artefacts = number("artefacts_found");
        views.push_back(std::move(view));
    }
    ui::relations().companions.Set(std::move(views));
}

void write_relations()
{
    if (!Actor())
        return;
    ui::Relations& relations = ui::relations();
    if (relations_pace.Due())
    {
        relations.numbers = ask_page<bool>("ui_pda_relations_tab.shows_numbers", false);
        relations.player = ui::person()(Actor()->object_id()).value_or(ui::PersonView{});
        write_relations_of_factions();
    }
    if ((relations.by_itself.Get() || !companions_pace.when) && companions_pace.Due())
        write_companions();
}

// ---- the contacts
PeoplePace contacts_pace{&PeoplePages::contacts_every};

void write_contacts()
{
    if (!Actor())
        return;
    ui::Contacts& contacts = ui::contacts();
    if ((contacts_pace.when && !contacts.by_itself.Get()) || !contacts_pace.Due())
        return;
    contacts.known_only = ask_page<bool>("ui_pda_contacts_tab.get_choice", false, pcstr("check_show_known"));
    contacts.by_itself = ask_page<bool>("ui_pda_contacts_tab.get_choice", true, pcstr("check_refresh"));

    const int count = ask_page<int>("ui_pda_contacts_tab.find_contacts", 0, contacts.known_only.Get());
    const int own = Actor()->Community();
    xr_vector<ui::ContactView> people;
    people.reserve(count);
    for (int i = 1; i <= count; ++i)
    {
        ui::ContactView view;
        view.id = u16(ask_page<int>("ui_pda_contacts_tab.contact_id", ui::PersonView::Nobody, i));
        view.trader = ask_page<bool>("ui_pda_contacts_tab.contact_is_trader", false, i);
        const std::optional<ui::PersonView> person = ui::person()(view.id);
        if (!person)
            continue;
        const int faction = factions().communities.find(person->faction);
        view.attitude = cell_of(RELATION_REGISTRY::GetCommunityRelation(faction, own)).attitude;
        people.push_back(view);
    }
    contacts.people.Set(std::move(people));
}

// ---- the encyclopaedia
PeoplePace articles_pace{&PeoplePages::articles_every};
int articles_seen{-1};

// Which pictures stand beside an article and which thing it is about.
xr_unique_ptr<CInifile> article_pictures;

pcstr line_of_article(const pcstr section, const shared_str& article)
{
    const bool has = article.size() && article_pictures->section_exist(section) &&
        article_pictures->line_exist(section, article.c_str());
    return has ? article_pictures->r_string(section, article.c_str()) : nullptr;
}

void show_article(const shared_str& id)
{
    ui::Encyclopedia& book = ui::encyclopedia();
    book.words = id.size() ? StringTable().translate(xr_string(id.c_str()).append("_text").c_str()) : shared_str();

    xr_vector<shared_str> pictures;
    if (const pcstr names = line_of_article("pictures", id))
    {
        string128 name;
        for (int i = 0, count = _GetItemCount(names); i < count; ++i)
            pictures.push_back(_GetItem(names, i, name));
    }
    book.pictures = pictures;

    const pcstr find = line_of_article("finds", id);
    book.find = find && pSettings->section_exist(find) ? shared_str(find) : shared_str();
}

void write_encyclopedia()
{
    if (!articles_pace.Due())
        return;
    const int now = ask_page<int>("ui_pda_encyclopedia_tab.get_revision", 0);
    if (now == articles_seen)
        return;
    articles_seen = now;

    ui::Encyclopedia& book = ui::encyclopedia();
    xr_vector<ui::ArticleView> chapters, articles;
    for (int i = 1;; ++i)
    {
        const shared_str id = ask_page<pcstr>("ui_pda_encyclopedia_tab.get_chapter", "", i);
        if (!id.size())
            break;
        chapters.push_back({id, StringTable().translate(id)});
    }
    const int chapter = ask_page<int>("ui_pda_encyclopedia_tab.get_open_chapter", 0);
    for (int i = 1; chapter > 0; ++i)
    {
        const shared_str id = ask_page<pcstr>("ui_pda_encyclopedia_tab.get_article", "", i);
        if (!id.size())
            break;
        const bool locked = ask_page<bool>("ui_pda_encyclopedia_tab.is_locked", false, id.c_str());
        articles.push_back({id, locked ? shared_str() : StringTable().translate(id), locked});
    }
    const int article = ask_page<int>("ui_pda_encyclopedia_tab.get_open_article", 0);
    const bool open = article > 0 && size_t(article) <= articles.size() && !articles[article - 1].locked;
    show_article(open ? articles[article - 1].id : shared_str());

    book.chapter = chapter - 1;
    book.article = open ? article - 1 : -1;
    book.chapters.Set(std::move(chapters));
    book.articles.Set(std::move(articles));
}
} // namespace

shared_str sources::sign_of_faction(const shared_str& faction)
{
    string128 name;
    strconcat(name, "ui_mm_faction_", faction.c_str());
    return CUITextureMaster::ItemExist(name) ? shared_str(name) : shared_str();
}

void sources::attach_pda_people()
{
    relations_pace.when = companions_pace.when = contacts_pace.when = articles_pace.when = 0;
    articles_seen = -1;
    string_path path;
    FS.update_path(path, "$game_config$", "plugins" DELIMITER "encyclopedia_pictures.ltx");
    article_pictures = xr_make_unique<CInifile>(path);

    ui::Relations& relations = ui::relations();
    relations.SetSource(write_relations);
    relations.show_numbers.Set([](const bool numbers) -> pcstr {
        tell_page("ui_pda_relations_tab.show_numbers", numbers);
        relations_pace.when = 0;
        return nullptr;
    });
    relations.renew_by_itself.Set([](const bool by_itself) -> pcstr {
        ui::relations().by_itself = by_itself;
        companions_pace.when = 0;
        return nullptr;
    });
    relations.order.Set([](const u16 who, const ui::Order order, const u8 value) -> pcstr {
        tell_page("ui_pda_relations_tab.give_order", int(who), order_names[size_t(order)], int(value));
        companions_pace.when = 0;
        return nullptr;
    });

    ui::Contacts& contacts = ui::contacts();
    contacts.SetSource(write_contacts);
    const auto choose = [](const pcstr name) {
        return [name](const bool on) -> pcstr {
            tell_page("ui_pda_contacts_tab.set_choice", name, on);
            contacts_pace.when = 0;
            return nullptr;
        };
    };
    contacts.show_known_only.Set(choose("check_show_known"));
    contacts.renew_by_itself.Set(choose("check_refresh"));
    contacts.renew.Set([]() -> pcstr {
        contacts_pace.when = 0;
        return nullptr;
    });

    ui::Encyclopedia& book = ui::encyclopedia();
    book.SetSource(write_encyclopedia);
    const auto open = [](const pcstr name) {
        return [name](const int number) -> pcstr {
            tell_page(name, number + 1);
            articles_pace.when = 0;
            return nullptr;
        };
    };
    book.open_chapter.Set(open("ui_pda_encyclopedia_tab.open_chapter"));
    book.open_article.Set(open("ui_pda_encyclopedia_tab.open_article"));
    book.renew.Set([]() -> pcstr {
        articles_seen = -1;
        articles_pace.when = 0;
        return nullptr;
    });
}

void sources::detach_pda_people()
{
    ui::Relations& relations = ui::relations();
    relations.SetSource({});
    relations.show_numbers.Set({});
    relations.renew_by_itself.Set({});
    relations.order.Set({});
    relations.companions.Clear();

    ui::Contacts& contacts = ui::contacts();
    contacts.SetSource({});
    contacts.show_known_only.Set({});
    contacts.renew_by_itself.Set({});
    contacts.renew.Set({});
    contacts.people.Clear();

    ui::Encyclopedia& book = ui::encyclopedia();
    book.SetSource({});
    book.open_chapter.Set({});
    book.open_article.Set({});
    book.renew.Set({});
    article_pictures.reset();
}
