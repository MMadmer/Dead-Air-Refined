// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The numbers of the systems (LIFE.md, 3): one structure for each, filled once with the rest of the rules and the same
// for every thread after that. The values here are those the base game lives by; run/life_measures.h names them for the
// settings and says how far each may go, so nothing here is checked again. Shares are thousandths.
#pragma once

#include "Ids.h"
#include "Numbers.h"

namespace life
{
struct Night // hours of the clock, the last not among them
{
    u32 from = 22, to = 5;
    [[nodiscard]] constexpr bool operator()(const Time at) const
    {
        const u32 clock = hour_of(at);
        return from > to ? clock >= from || clock < to : clock >= from && clock < to;
    }
};

struct FightMeasures
{
    s32 at_home = 1250, by_surprise = 1300; // of the strength
    s32 at_night = 700;                     // of what men hit in the dark
    s32 least_hit = 10, most_hit = 800;     // of one in a round
    s32 for_home = 100;                     // more losses are borne there
    s32 pack_breaks_at = 350;
    s32 gives_up_to = 3 * whole;            // so many times stronger: whoever can speak lays down his arms
    s32 overrun = 500;                      // of the others' strength: whoever has less calls for help
    u32 most_rounds = 30;
    u32 shots = 10;                         // of each in a round, what counts of them
    Time shaken = 6 * hour, driven_off = 2 * day; // people and packs keep away
    Time short_rest = 10 * minute, help_stays = 2 * hour;
    Night night{21, 5};
};

struct CompanyMeasures
{
    Time moment = minute;            // until whoever was interrupted is asked what he wants
    Time fright = 2 * hour;          // at the place it ran to
    Time ask_again = hour;           // a script, or those who have not come yet
    Time stuck = 6 * hour;           // whoever has neither a home nor a way there
    Time watched = 3 * hour;         // a walk of the game, until it is told once more
    Time parting = 30 * minute;      // after a hazard, until the shelter is left
    Time first_stay = day / 2;       // of newcomers in their new home
    Time held_for = 5 * day;         // of a captive nobody comes for
    Night night{22, 5};
    u32 near_enough = 1100;          // metres: whoever has no more left goes on in the dark
    u32 within_place = 150;          // metres
    u32 longest_pause = 4;           // it doubles from an hour on
    u32 longest_watch = 6, longest_hold = 12; // hours more, while nobody comes for a post or a stake
    u32 tries_again = 2;             // whose goal was taken
    s32 calmed = -150;               // the fear of a place a patrol has walked through
    s32 thanks = 15;                 // to a guide
    s32 in_vain = 300;               // of what an errand gives, when nothing came of it
    s32 worth[Limits::steps]{1000, 1400, 1900, 2500}; // of a man in a fight, by his step
    s32 grades[3]{700, 1000, 1400};  // of beasts
    s32 hurt = 400;                  // what a wounded man is worth of a sound one
};

struct MeetingMeasures
{
    Night night{21, 5};
    s32 seen_by_day = 900, seen_by_night = 450, seen_by_its_lamp = 200, seen_for_each = 30;
    s32 owes = 20, likes = 50, hates = 30; // what a tie is worth from which on it decides
    s32 hopeless = 2500;                   // so much stronger, and whoever can speak does not fight
    s32 surest = 950;
    Time a_word = 10 * minute, in_passing = 2 * hour, wary = 6 * hour, to_part = hour;
};

struct ChoiceMeasures
{
    s32 factor_least = 50, factor_most = 5 * whole;
    Time half_way = 2 * hour;      // a way of so long is worth half
    Time fields_full = 2 * day;    // after an emission
    Time looked_for = 5 * day;     // whoever is missing
    Time parting = 30 * minute;    // after a hazard, until the shelter is left
    s32 clearly_enough = 800;      // of the strength of a pack for a hunt
    Night night{22, 5};
    u32 camp_within = 600;         // metres
    u32 unloved = 3000;            // metres a home is worth that has neither a mark nor an owner of theirs
    s32 frightful = 500;           // nobody camps there
};

struct FactionMeasures
{
    Time look = 30 * minute;       // between two looks at an assault
    Time dawn = 5 * hour + 30 * minute; // of the day: an assault begins
    Time longest_campaign = 15 * day, raid_rest = 2 * day, changed_lately = 2 * day;
    Time assault_stays = 6 * hour, watch = 12 * hour;
    u32 measured_by = 50;          // people: the faction every fact of a war is measured by
    s32 drift_bound = 200;         // in ten days; it falls by a tenth a day
    s32 drift_told = 50, drift_back = 5;
    u32 orders_a_day = 2;
    u32 stakes_looked_at = 8;      // by a council before it gives up for the day
    u32 ring = 1000;               // metres of one of the three rings of influence
    u32 meets_them = 3000;         // metres a guide goes to newcomers
    u32 most_tries = 2;
    // Of the strength of those who live at a stake: what is gathered against it, and with how little nobody sets out.
    s32 gathers = 1300, gathers_least = whole, weaker_neighbour = 1500;
};

struct HazardMeasures
{
    Time scripts_silent = 2 * hour; // they said that it rages and never that it is over
    Time parting = hour;            // for guests of one shelter to leave each other in peace
    s32 under_a_roof = 400;         // of the harm: in a camp that is no shelter
    s32 ran_for_it = 400;           // with a shelter within reach while it raged
    s32 suit[Limits::steps]{1300, 1000, 750, 500}; // of the harm, by the step of whoever wears it
    u32 weight = 60;                // of its entry in the journal
};

struct BeastMeasures
{
    Time between_rare = 3 * day;   // of one family, in the whole Zone
    Time fright = 2 * day;         // of fire and losses
    s32 frightful = 500;           // fear of a place at which a pack leaves it
    s32 outmatched = 1300;         // so much stronger than whoever is there it has to be to come for them
    s32 large = 3 * whole;         // of its worth: no beast for beginners, and no quick end
};

struct PlaceMeasures
{
    Time news_half = 2 * day;      // so fast what is known at a place grows old
    Time blood_dries = 2 * day;    // so long a place counts as emptied by a fight
    Time lines_wait = 3 * day;     // for the birth lines of a place to name somebody
    Time on_the_way = 4 * day;     // at most, for whoever comes for a role
    Time role_given_up = 8 * day;
    Time comes_least = 6 * hour, comes_most = 30 * hour; // whoever takes a role sets out
    s32 fear_most = 2 * whole;
};

struct ShiftMeasures
{
    Time owl = 3 * hour;           // a night owl lives that much later
    Time soon = 10 * minute;       // a part of the day that ends sooner is over for whoever chooses now
    Time handover = 5 * minute;    // the next man is on his way to the post
    Time longer = 30 * minute;     // nobody has come: the watch goes on
    Time good_sleep = 3 * hour;
    Time woken_after = 4 * hour;   // a sleeper may be called to a post
    Time shelter_most = 6 * hour;
    Night night{21, 6};
    s32 tired = 850;               // of the need of rest: he is not called any more
};

struct PeopleMeasures
{
    s32 friendship = 20;           // of a tie: a friend from here on, a foe below minus it
    s32 loyal = 20;                // of a trait: who comes for his friend
    s32 of_evenings = 30;          // evenings alone make nobody a closer friend
    s32 hurt_below = 60;           // health at which somebody the core meets counts as wounded
    u32 night_owls = 12;           // one in so many
    u32 dream_days = 20;           // before character may bend it
};

struct StoreMeasures
{
    s32 most_held = 1400;          // of the intended store: there the index of supply is at its greatest
    s32 least_index = 500, most_index = 1200, index_step = 50;
    s32 landed_a_day = 3000;       // of a day's need, that comes from outside in a day at most
    s32 leaves_a_day = 250;        // of the artefacts a base holds
    s32 scarcity = 150;            // on a price where the index is at its least
    s32 kept_back = 600;           // of its own store a base keeps before it sends anything to another
    u32 meals = 3, dressings = 2, loads_of_rounds = 2; // for the way
};

struct JournalMeasures
{
    Time remembered_offer = 2 * day; // how long the giver can say why it is no more
    Time pursued = 10 * day;
    u32 offers_a_day = 2;            // new ones at a base
    s32 friendship = 10;             // the least tie of one who asks after another
};

struct AirMeasures
{
    Time asks_again = 30 * minute;
    Time kept_after = 12 * hour;     // a call that was met: whoever comes late is told so
    Time call_least = 3 * hour, call_most = 24 * hour;
    Time mourned = 3 * day;
    Time remembered_offer = 3 * day; // why it is no more, for whoever asks
    s32 friendship = 30;
    s32 liking = 10;                 // of a tie: his death is a loss
    u32 near_lair = 1500;            // metres
    s32 price_by_word = 700;         // of what a base gives for it, which leaves something to the buyer
};

struct RoadMeasures
{
    s32 wounded = 700, loaded = 850; // of the usual pace
    u32 fear_of_danger = 4;          // a stretch costs its length times 1 + 4 danger
    u32 on_the_level = 4;            // what happened elsewhere on a level counts this many times less
};

struct Measures
{
    FightMeasures fights;
    CompanyMeasures companies;
    MeetingMeasures meetings;
    ChoiceMeasures choice;
    FactionMeasures factions;
    HazardMeasures hazards;
    BeastMeasures beasts;
    PlaceMeasures places;
    ShiftMeasures shifts;
    PeopleMeasures people;
    StoreMeasures stores;
    JournalMeasures journal;
    AirMeasures air;
    RoadMeasures roads;
};
} // namespace life
