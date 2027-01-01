// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pages of the PDA: the tasks, the ranks, the relations with the companions, the contacts, the encyclopaedia, the
// journal and the pages of other layouts. The game's side fills it (xrGame/interface/sources/PdaPagesSource.cpp and
// PdaPeopleSource.cpp). Lists that may be long are asked row by row, for the rows that are seen.
#pragma once

#include "xrInterface/Model/Map.h"
#include "xrInterface/Model/Person.h"

#include <array>

namespace ui
{
// ---- the tasks
enum class StepState : u8
{
    Ahead,
    Current,
    Done,
    Failed
};

struct StepView
{
    u16 id{}; // from 1; 0 is the task itself
    shared_str words;
    StepState state{};
    bool placed{}; // it has a mark on a map
    bool marked{}; // and the mark is shown

    bool operator==(const StepView&) const = default;
};

struct TaskView
{
    shared_str id, name, icon;
    bool story{}, read{};
    bool followed{};      // the one of its kind the player follows
    u16 step{};           // the step in progress, 0: the task itself
    bool placed{}, marked{}; // as of a step
    bool leads{};         // its mark can be found: there is an object and a mark over it
    xr_vector<StepView> steps;

    [[nodiscard]] const shared_str& key() const { return id; }
    bool operator==(const TaskView&) const = default;
};

// Which kinds of marks the maps show.
struct MarksShown
{
    bool treasures{true}, primary_objects{true}, secondary_tasks{true}, quest_people{true};

    bool operator==(const MarksShown&) const = default;
};

class Tasks final : public Model
{
public:
    // Those in progress, the weightiest first.
    List<TaskView> tasks{*this};
    Field<MarksShown> shown{*this};

    // The task and its step; 0: the task itself.
    Command<const shared_str&, u16> follow;
    Command<const shared_str&, u16, bool> mark;
    // Puts the mark on the map and tells where it is.
    Query<std::optional<MapPlace>, const shared_str&, u16> find;
    Query<std::optional<MapCard>, const shared_str&, u16> card;
    Command<const MarksShown&> show_marks;
    // The layout shows a task of each kind at once.
    Command<> follow_two;
};
Tasks& tasks();

// ---- the ranks
// A row of the rating: a person by his number, and the scripts' own words about him.
struct RankView
{
    int place{};
    u16 id{PersonView::Nobody};
    shared_str name, numbered; // numbered: with the place before it, as the scripts give it
    shared_str words, hint, icon;

    bool operator==(const RankView&) const = default;
};

// What is known of somebody of the rating.
struct RankCard
{
    std::optional<PersonView> person;
    int place{};
    shared_str level, seen; // where and when he was met
    int stalkers{}, mutants{}, artefacts{}, sold{};
};

struct FeatView
{
    shared_str id, name, words, hint, icon;

    [[nodiscard]] const shared_str& key() const { return id; }
    bool operator==(const FeatView&) const = default;
};

// A faction of the war of factions, as the scripts tell of it.
struct FactionStanding
{
    static constexpr int WarStates = 5;

    shared_str id, name, icon, icon_big, target, target_words, location;
    shared_str war_state[WarStates], war_state_words[WarStates];
    int members{}, bonus{}, goodwill{};
    float resource{}, power{};

    [[nodiscard]] const shared_str& key() const { return id; }
    bool operator==(const FactionStanding&) const = default;
};

class Ranks final : public Model
{
public:
    Field<PersonView> player{*this};
    Field<shared_str> money{*this};
    // The numbers of the player, in the order of the layout.
    Field<xr_vector<shared_str>> deeds{*this};
    Field<bool> dates{*this}; // the first of them is the time in the Zone, told by the engine
    List<FeatView> feats{*this};
    // How many are in the rating; `counted` grows when it was made anew.
    Field<int> people{*this};
    Field<u32> counted{*this};
    Field<RankView> own{*this};
    List<FactionStanding> factions{*this};
    // Textures, and the section of the weapon.
    Field<shared_str> beast{*this}, beast_back{*this}, weapon{*this};

    // The layout has places for so many deeds; the first may be the time in the Zone.
    Command<int, bool> ask;
    Query<RankView, int> row; // from 0
    Query<std::optional<RankCard>, int> card;
};
Ranks& ranks();

class FactionWar final : public Model
{
public:
    Field<FactionStanding> our{*this}, enemy{*this};
    Field<int> members_most{*this, 1};
    Field<float> resource_most{*this, 1.f}, power_most{*this, 1.f};
};
FactionWar& faction_war();

// ---- the numbers of the player in other layouts
struct DeedView
{
    shared_str name, count, points;
    std::optional<u32> color;
};

class Deeds final : public Model
{
public:
    Field<PersonView> player{*this};

    // Nothing: the section has no points.
    Query<std::optional<int>, const shared_str&> points;
    Query<xr_vector<DeedView>, const shared_str&> of_section;
    Query<DeedView, const shared_str&> of_faction;
};
Deeds& deeds();

// ---- the relations of the factions, and the companions
struct FactionView
{
    struct Cell
    {
        int goodwill{};
        Attitude attitude{Attitude::None}; // None: of a faction to itself

        bool operator==(const Cell&) const = default;
    };

    shared_str id, name, sign;
    Cell player;
    xr_vector<Cell> others; // in the order of the rows

    [[nodiscard]] const shared_str& key() const { return id; }
    bool operator==(const FactionView&) const = default;
};

enum class Order : u8
{
    Move,     // 1 wait, 2 follow
    Distance, // 1 far, 2 near
    Combat,   // 1 aggressive, 2 passive, 3 defensive
    Stealth,  // 1 on, 2 off
    Gather,
    Loot,
};
inline constexpr size_t OrderKinds = 6;

struct CompanionView
{
    u16 id{PersonView::Nobody};
    u32 squad{};
    bool leader{};
    std::optional<int> health; // in hundredths; none: he is not here
    std::optional<int> metres; // none: on another level
    shared_str level;
    std::array<u8, OrderKinds> orders{};
    bool may_go{}, may_travel{};
    int stalkers{}, mutants{}, artefacts{};

    [[nodiscard]] u16 key() const { return id; }
    bool operator==(const CompanionView&) const = default;
};

class Relations final : public Model
{
public:
    // To everybody at once.
    static constexpr u16 All = PersonView::Nobody;

    Field<PersonView> player{*this};
    List<FactionView> factions{*this};
    Field<bool> numbers{*this}; // instead of signs, kept with the game
    List<CompanionView> companions{*this};
    Field<bool> by_itself{*this, true}; // the companions are looked at again by themselves

    Command<bool> show_numbers, renew_by_itself;
    Command<u16, Order, u8> order;
};
Relations& relations();

// ---- the contacts
struct ContactView
{
    u16 id{PersonView::Nobody};
    Attitude attitude{Attitude::Neutral};
    bool trader{};

    [[nodiscard]] u16 key() const { return id; }
    bool operator==(const ContactView&) const = default;
};

class Contacts final : public Model
{
public:
    List<ContactView> people{*this};
    Field<bool> known_only{*this}, by_itself{*this, true};

    Command<bool> show_known_only, renew_by_itself;
    Command<> renew;
};
Contacts& contacts();

// ---- the encyclopaedia
struct ArticleView
{
    shared_str id, name;
    bool locked{};

    [[nodiscard]] const shared_str& key() const { return id; }
    bool operator==(const ArticleView&) const = default;
};

class Encyclopedia final : public Model
{
public:
    List<ArticleView> chapters{*this};
    List<ArticleView> articles{*this}; // of the open chapter
    Field<int> chapter{*this, -1}, article{*this, -1};
    Field<shared_str> words{*this}; // of the open article
    Field<xr_vector<shared_str>> pictures{*this};
    Field<shared_str> find{*this}; // the section of the thing the article is about

    Command<int> open_chapter, open_article;
    Command<> renew; // the lists of the scripts may be of another game by now
};
Encyclopedia& encyclopedia();

// ---- the journal
struct NewsView
{
    shared_str caption, sign, words, time, picture;
};

class Journal final : public Model
{
public:
    Field<shared_str> day{*this}, now{*this};
    Field<bool> earlier{*this}, later{*this}; // there is such a day
    Field<int> count{*this};
    Field<u32> told{*this}; // grows with any change of what is listed
    Field<PersonView> player{*this};

    Query<NewsView, int> news; // from 0, the newest first
    Command<int> turn;         // by so many days
    Command<> today;
    Command<bool, bool> show;  // the news, the talks
};
Journal& journal();
} // namespace ui
