// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The air (docs/dead-air/STORIES.md): what people write to each other over their PDAs, as the player meets with it. A
// line waits until he has an eye for it - never over a talk, a task of the story, an emission or a fight - and what is
// of little worth to him goes to the log of his PDA without a sound. Whoever wrote may be asked of it, and helped.
#include "pch_script.h"

#include "run/life_carry.h"
#include "run/life_decisions.h"
#include "run/life_lua.h"
#include "run/life_stories.h"

#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "alife/game_news.h"
#include "alife/life_facts.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "base/ai_space.h"
#include "interface/GameUI.h"
#include "xrInterface/Views/Talk/UITalkWnd.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "item/inventory_item.h"
#include "level/map_manager.h"
#include "object/Level.h"
#include "player/Actor.h"
#include "xrLocalization/StringTable.h"

#include "xrCore/Tuning.h"
#include "xrLife/Names.h"

namespace LifeAir
{
namespace
{
using life::Index;
using life::none;
using life::none8;

struct Hearing
{
    u32 turn_every, quiet_after_news, quiet_after_fight, waits_most, calm, same_talk;
    float hurt_by;
    s32 worth_now, worth_calm;
    life::Time remembered;
    shared_str mark;

    void Read(const Tuning::Section& in)
    {
        in(turn_every, "turn_every");
        in(quiet_after_news, "quiet_after_news");
        in(quiet_after_fight, "quiet_after_fight");
        in(hurt_by, "hurt_by");
        in(waits_most, "waits_most");
        in(calm, "calm", 1);
        in(worth_calm, "worth_calm", 0);
        in(worth_now, "worth_now", worth_calm);
        in(same_talk, "same_talk");
        in(remembered, "remembered", 0, 10'000);
        remembered *= life::hour;
        in(mark, "mark");
    }
};
const Tuning::Table<Hearing> g_hearing{"engine_life_air"};

struct Worth
{
    s32 followed, about_him, tied, on_his_level, asks;

    void Read(const Tuning::Section& in)
    {
        in(followed, "followed");
        in(about_him, "about_him");
        in(tied, "tied");
        in(on_his_level, "on_his_level");
        in(asks, "asks");
    }
};
const Tuning::Table<Worth> g_worth{"engine_life_air_worth"};

struct Line
{
    u32 number = 0; // of life::Said
    u32 since = 0;
    s32 worth = 0;
    bool direct = false;
};
struct Mark // of whoever calls, on the map of the PDA
{
    u32 talk = 0;
    u16 object = 0xffff;
    auto operator<=>(const Mark&) const = default;
};

xr_vector<Line> s_waiting;
xr_vector<Mark> s_marks;
xr_vector<u32> s_followed; // talks the player has seen a line of, the newest last
u32 s_next_turn = 0, s_last_shown = 0, s_last_fight = 0;
float s_health = 0;

const life::Said* line_of(const life::State& s, const u32 number)
{
    const auto it = std::ranges::lower_bound(s.said, number, {}, &life::Said::number);
    return it != s.said.end() && it->number == number ? &*it : nullptr;
}

const life::Talk* talk_of(const life::State& s, const u32 key)
{
    const auto it = std::ranges::find(s.talks, key, &life::Talk::key);
    return it == s.talks.end() ? nullptr : &*it;
}

// What a function of the scripts answers in words; empty when it has none.
template <typename... Arguments>
xr_string asked(const pcstr function, const Arguments&... arguments)
{
    if (!LifeLua::Ask(function, 1, arguments...))
        return {};
    lua_State* const L = GEnv.ScriptEngine->lua();
    const pcstr text = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : nullptr;
    xr_string words = text ? text : "";
    lua_pop(L, 1);
    return words;
}

u16 object_of(const LifeView::World& world, const life::Serial who)
{
    if (who == life::the_player)
        return Actor() ? Actor()->ID() : 0xffff;
    const Index i = world.state->person(who);
    return i == none ? 0xffff : world.state->people[i].object;
}

// What he holds, or the dearest of what he has with him.
u16 weapon_of(const u16 owner)
{
    if (const auto* const near = smart_cast<CInventoryOwner*>(Level().Objects.net_Find(owner)))
        if (const PIItem item = near->inventory().ActiveItem())
            return item->object_id();
    const auto objects = [](const u16 id) { return ai().alife().objects().object(id, true); };
    const CSE_ALifeDynamicObject* const far = owner == 0xffff ? nullptr : objects(owner);
    if (!far)
        return 0xffff;
    u16 best = 0xffff;
    u32 cost = 0;
    for (const u16 id : far->children)
        if (const auto* const weapon = smart_cast<CSE_ALifeItemWeapon*>(objects(id));
            weapon && (best == 0xffff || weapon->m_dwCost > cost))
            best = id, cost = weapon->m_dwCost;
    return best;
}

LifeStories::Ear ear_of(const LifeView::World& world)
{
    LifeStories::Ear ear;
    ear.language = StringTable().GetCurrentLanguage().c_str();
    if (Actor())
        ear.player = Actor()->Name();
    ear.where = [&world](const Index place, const Index vertex) -> xr_string {
        if (place < world.map->places.size())
            return asked("dead_air_x64_life_air.where", u32(world.map->places[place].object));
        if (vertex >= world.map->vertices.size())
            return {};
        const life::Vertex& at = world.map->vertices[vertex];
        return asked("dead_air_x64_life_air.where_at", u32(vertex), at.x, at.y, at.z);
    };
    ear.thing = [&world](const life::Serial who, const u32 good) -> xr_string {
        const shared_str section = LifeGoods::DearestOf(object_of(world, who), good);
        return section.size() ? asked("dead_air_x64_life_air.name_of", section.c_str()) : xr_string();
    };
    ear.arm = [&world](const life::Serial who) -> xr_string {
        const u16 weapon = weapon_of(object_of(world, who));
        return weapon == 0xffff ? xr_string() : asked("dead_air_x64_life_air.arm", u32(weapon));
    };
    return ear;
}

// ---- what is worth the player's eye ---------------------------------------------------------------------------------

bool is_enemy(const LifeView::World& world, const life::Serial serial)
{
    const life::State& s = *world.state;
    const Index who = s.person(serial);
    const size_t all = world.rules->communities.size();
    if (who == none || s.people[who].community >= all || s.player.community >= all)
        return false;
    const size_t pair = s.people[who].community * all + s.player.community;
    return pair < s.relations.size() && s.relations[pair].value < world.rules->limit.hostile_below;
}

// What enemies write to everybody he reads where the game lets him (`air_enemies`); who of them calls for help and
// where he lies, never.
bool is_for_player(const LifeView::World& world, const life::Said& said)
{
    const life::State& s = *world.state;
    if (said.direct || said.channel == s.player.community)
        return true;
    if (said.channel != none8)
        return false;
    const life::Talk* const talk = talk_of(s, said.talk);
    const bool calls = talk && talk->call != life::CallKind::None;
    if (calls && is_enemy(world, talk->cast[0]))
        return false;
    return world.rules->limit.air_enemies || !is_enemy(world, said.who);
}

s32 worth_of(const LifeView::World& world, const life::Said& said)
{
    const life::State& s = *world.state;
    s32 worth = said.loud;
    if (std::ranges::contains(s_followed, said.talk))
        worth += g_worth->followed;
    if (said.to == life::the_player || std::ranges::contains(said.cast, life::the_player))
        worth += g_worth->about_him;
    const Index who = s.person(said.who);
    if (who == none)
        return worth;
    if (life::read::tie(s, who, life::the_player))
        worth += g_worth->tied;
    if (const Index company = s.people[who].company; company < s.companies.size())
    {
        const Index vertex = s.companies[company].vertex;
        if (vertex < world.map->vertices.size() && world.map->vertices[vertex].level == s.player.level)
            worth += g_worth->on_his_level;
    }
    if (const life::Talk* const talk = talk_of(s, said.talk); talk && talk->flags & life::TalkFlags::Asks)
        worth += g_worth->asks;
    return worth;
}

// The longer it was quiet, the less a line needs to be worth. A talk he is reading goes on before his eyes.
s32 worth_asked(const u32 now, const u32 talk)
{
    if (!s_followed.empty() && s_followed.back() == talk && now - s_last_shown < g_hearing->same_talk)
        return g_hearing->worth_calm;
    const u32 calm = g_hearing->calm, quiet = std::min(now - s_last_shown, calm);
    return g_hearing->worth_now - s32(u64(g_hearing->worth_now - g_hearing->worth_calm) * quiet / calm);
}

void look_for_a_fight(const u32 now)
{
    const float health = Actor()->GetfHealth();
    if (health < s_health - g_hearing->hurt_by)
        s_last_fight = now;
    s_health = health;
}

bool has_an_eye_for_it(const u32 now)
{
    if (!Actor() || !Actor()->g_Alive())
        return false;
    look_for_a_fight(now);
    if (now - Actor()->last_news_shown() < g_hearing->quiet_after_news && Actor()->last_news_shown())
        return false;
    if (s_last_fight && now - s_last_fight < g_hearing->quiet_after_fight)
        return false;
    const CGameUI* const ui = CurrentGameUI();
    if (!ui || ui->TalkMenu->IsShown())
        return false;
    return LifeLua::Truth("dead_air_x64_life_air.is_free", true);
}

void show(const u32 number, const bool aloud) { LifeLua::Do("dead_air_x64_life_air.show", number, aloud); }

void follow(const u32 talk)
{
    std::erase(s_followed, talk);
    s_followed.push_back(talk);
    if (s_followed.size() > life::Limits::talks)
        s_followed.erase(s_followed.begin());
}

// Whoever calls says where he is. His mark is there from the moment his words have reached the player to the end of it.
void mark(const LifeView::World& world)
{
    const life::State& s = *world.state;
    xr_vector<Mark> marks;
    for (const life::Talk& talk : s.talks)
    {
        if (talk.call == life::CallKind::None || talk.flags & (life::TalkFlags::Done | life::TalkFlags::Taken))
            continue;
        const auto first = std::ranges::find(s.said, talk.key, &life::Said::talk);
        const Index caller = s.person(talk.cast[0]);
        if (first == s.said.end() || caller == none || s.people[caller].object == 0xffff ||
            !is_for_player(world, *first) || std::ranges::contains(s_waiting, first->number, &Line::number))
            continue;
        marks.push_back({talk.key, s.people[caller].object});
    }
    std::ranges::sort(marks);
    if (marks == s_marks)
        return;
    CMapManager& maps = Level().MapManager();
    for (const Mark& old : s_marks)
        if (!std::ranges::contains(marks, old.object, &Mark::object))
            maps.RemoveMapLocation(g_hearing->mark, old.object);
    for (const Mark& mark : marks)
    {
        if (std::ranges::contains(s_marks, mark.object, &Mark::object))
            continue;
        if (CMapLocation* const location = maps.Find(maps.AddMapLocation(g_hearing->mark, mark.object)))
            location->SetHint(s.name(s.name_of(s.people[s.person_of(mark.object)].serial)));
    }
    s_marks = std::move(marks);
}

void turn(const LifeView::World& world, const u32 now)
{
    mark(world);
    // What nobody looked at in time is read in the PDA, in the order it was written.
    for (size_t i = 0; i < s_waiting.size();)
    {
        const Line line = s_waiting[i];
        if (line.direct || now - line.since < g_hearing->waits_most)
        {
            ++i;
            continue;
        }
        s_waiting.erase(s_waiting.begin() + i);
        show(line.number, false);
    }
    if (s_waiting.empty() || !has_an_eye_for_it(now))
        return;
    // Of one talk a later line does not come before an earlier one.
    const life::State& s = *world.state;
    const Line* best = nullptr;
    for (const Line& line : s_waiting)
    {
        const life::Said* const said = line_of(s, line.number);
        const bool waits = said && std::ranges::any_of(s_waiting, [&](const Line& other) {
            const life::Said* const before = other.number < line.number ? line_of(s, other.number) : nullptr;
            return before && before->talk == said->talk;
        });
        if (!waits && (!best || line.worth > best->worth))
            best = &line;
    }
    if (!best)
        return;
    const life::Said* const chosen = line_of(s, best->number);
    if (!best->direct && best->worth < worth_asked(now, chosen ? chosen->talk : 0))
        return;
    const u32 number = best->number;
    std::erase_if(s_waiting, [number](const Line& line) { return line.number == number; });
    if (const life::Said* const said = line_of(s, number))
        follow(said->talk);
    show(number, true);
    s_last_shown = now;
}

// ---- what the script asks -------------------------------------------------------------------------------------------

void put(luabind::object& row, const pcstr key, const xr_string& value)
{
    if (!value.empty())
        row[key] = value.c_str();
}

void put_writer(luabind::object& row, const LifeView::World& world, const life::Serial serial)
{
    const life::State& s = *world.state;
    row["serial"] = serial;
    put(row, "name", s.name(s.name_of(serial)));
    const Index i = s.person(serial);
    if (i == none)
        return;
    row["object"] = u32(s.people[i].object);
    if (s.people[i].community < world.rules->communities.size())
        put(row, "community", world.rules->communities[s.people[i].community].name);
}

luabind::object air_line(lua_State* const L, const u32 number)
{
    const LifeView::World& world = LifeView::Now();
    const life::Said* const said = world ? line_of(*world.state, number) : nullptr;
    if (!said)
        return luabind::object();
    luabind::object row = luabind::newtable(L);
    row["number"] = said->number;
    row["talk"] = said->talk;
    row["ago"] = life::since(LifeView::Moment(), said->time);
    row["direct"] = said->direct;
    row["loud"] = u32(said->loud);
    put_writer(row, world, said->who);
    put(row, "text", LifeStories::Say(world, *said, ear_of(world)));
    if (said->channel < world.rules->communities.size())
        put(row, "channel", world.rules->communities[said->channel].name);
    if (said->place < world.map->places.size())
        row["place"] = u32(world.map->places[said->place].object);
    if (const life::Talk* const talk = talk_of(*world.state, said->talk); talk && talk->call != life::CallKind::None)
        row["call"] = life::names::calls[size_t(talk->call)];
    return row;
}

// The call or the last line of somebody, or of one who goes with him.
struct Matter
{
    const life::Talk* talk = nullptr;
    life::Said said;
};

bool matter_of(const LifeView::World& world, const u16 object, Matter& matter)
{
    const life::State& s = *world.state;
    const Index person = s.person_of(object);
    if (person == none)
        return false;
    const Index company = s.people[person].company;
    const auto with_him = [&](const life::Serial serial) {
        const Index i = s.person(serial);
        return i == person || (i != none && company != none && s.people[i].company == company);
    };
    for (const life::Talk& talk : s.talks)
    {
        if (talk.call == life::CallKind::None || !with_him(talk.cast[0]) || talk.row >= world.rules->stories.size())
            continue;
        matter.talk = &talk;
        matter.said = {.who = talk.cast[0], .talk = talk.key,
            .text = world.rules->remarks[world.rules->stories[talk.row].first_remark].words.first, .about = talk.about,
            .amount = talk.amount, .place = talk.place, .flags = talk.is, .vertex = talk.vertex};
        std::ranges::copy(talk.cast, matter.said.cast);
        return true;
    }
    // Of his own lines the last the player may have read.
    const life::Serial serial = s.people[person].serial;
    for (auto it = s.said.rbegin();
         it != s.said.rend() && life::since(LifeView::Moment(), it->time) < g_hearing->remembered; ++it)
        if (it->who == serial && is_for_player(world, *it))
        {
            matter.said = *it;
            return true;
        }
    return false;
}

luabind::object air_matter(lua_State* const L, const u32 object)
{
    const LifeView::World& world = LifeView::Now();
    Matter matter;
    if (!world || object >= 0xffff || !matter_of(world, u16(object), matter))
        return luabind::object();
    const LifeStories::Ear ear = ear_of(world);
    luabind::object row = luabind::newtable(L);
    put(row, "face", LifeStories::Aside(world, matter.said, "face", ear));
    put(row, "thanks", LifeStories::Aside(world, matter.said, "thanks", ear));
    put_writer(row, world, matter.said.who);
    if (!matter.talk)
        return row;
    const life::Talk& talk = *matter.talk;
    using namespace life;
    row["key"] = talk.key;
    row["call"] = names::calls[size_t(talk.call)];
    row["coming"] = (talk.flags & TalkFlags::Coming) != 0;
    row["done"] = (talk.flags & TalkFlags::Done) != 0;
    row["owes"] = (talk.flags & TalkFlags::Owes) != 0;
    row["by_player"] = talk.cast[1] == life::the_player;
    row["amount"] = talk.amount;
    if (talk.need)
        row["offer"] = talk.need;
    if (talk.call == CallKind::Goods || talk.call == CallKind::Sale)
        row["good_kind"] = talk.about;
    return row;
}

// The player has come: he promises it, or it is done and so much money was given for it (taken: less than nothing).
void air_answer(const u32 talk, const bool met, const s32 money)
{
    LifeFacts::Tell(life::fact::Answer{.talk = talk, .met = met, .money = money});
}

// A script of the game says that this has just happened to him: the stories of this `event` may be told of it. `thing`
// is the section of what it is about; without one it is about whom it was done to.
void air_happened(const pcstr event, const u32 who, const u32 whom, const pcstr thing, const s32 amount)
{
    const LifeView::World& world = LifeView::Now();
    if (!world || !event)
        return;
    const life::State& s = *world.state;
    const u32 player = Actor() ? Actor()->ID() : 0xffff;
    const auto serial = [&](const u32 object) {
        const Index i = object < 0xffff && object != player ? s.person_of(u16(object)) : none;
        return object < 0xffff && object == player ? life::the_player : i == none ? life::nobody : s.people[i].serial;
    };
    life::fact::Happened fact{.event = event, .who = serial(who), .whom = serial(whom), .amount = amount};
    const int good = thing && *thing ? LifeGoods::KindOf(thing) : -1;
    const Index other = whom < 0xffff ? s.person_of(u16(whom)) : none;
    if (good >= 0)
        fact.about = u32(good), fact.is = life::EntryFlags::Good;
    else if (other != none)
        fact.about = s.people[other].community, fact.is = life::EntryFlags::Community;
    else if (const auto* const beast = whom < 0xffff ? smart_cast<CSE_ALifeMonsterAbstract*>(
                 ai().alife().objects().object(u16(whom), true)) : nullptr)
        if (const auto pack = std::ranges::find(s.companies, beast->m_group_id, &life::Company::object);
            beast->m_group_id != 0xffff && pack != s.companies.end() && pack->family != none8)
            fact.about = pack->family, fact.is = life::EntryFlags::Beasts;
    // (Whoever speaks is known, or anybody may.)
    if (who < 0xffff && fact.who == life::nobody)
        return;
    LifeFacts::Tell(std::move(fact));
}

// To the log of the PDA alone, without a sound.
void air_log(const pcstr caption, const pcstr text, const pcstr icon)
{
    if (!Actor())
        return;
    GAME_NEWS_DATA news;
    news.news_caption = caption;
    news.news_text = text;
    news.texture_name = icon;
    Actor()->AddGameNews(std::move(news), false);
}

void forget()
{
    s_waiting.clear();
    s_followed.clear();
    s_marks.clear();
    s_next_turn = s_last_shown = s_last_fight = 0;
    s_health = 0;
}
} // namespace
} // namespace LifeAir

// ---- the bridge -----------------------------------------------------------------------------------------------------

namespace LifeCarry
{
Carried Carry(const Order& order, const life::intent::Say& what)
{
    const life::Said* const said = LifeAir::line_of(*order.world.state, what.said);
    if (!said)
        return Carried::Void;
    if (LifeDecisions::HeldByScript(LifeDecisions::Decision::News) || !LifeAir::is_for_player(order.world, *said))
        return Carried::Done;
    LifeAir::s_waiting.push_back(
        {what.said, Device.dwTimeGlobal, LifeAir::worth_of(order.world, *said), said->direct});
    return Carried::Done;
}
} // namespace LifeCarry

namespace LifeTurns
{
void Air(const LifeView::World& world, const Spent spent)
{
    if (Device.dwTimeGlobal < LifeAir::s_next_turn || spent())
        return;
    LifeAir::s_next_turn = Device.dwTimeGlobal + LifeAir::g_hearing->turn_every;
    LifeAir::turn(world, Device.dwTimeGlobal);
}
} // namespace LifeTurns

struct LifeAirScriptExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void LifeAirScriptExport::script_register(lua_State* luaState)
{
    using namespace luabind;
    using namespace LifeAir;

    module(luaState, "life_engine")
    [
        def("air_line", &air_line),
        def("air_matter", &air_matter),
        def("air_answer", &air_answer),
        def("air_happened", &air_happened),
        def("air_log", &air_log),
        def("air_forget", &forget)
    ];
}
