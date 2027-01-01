// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The numbers of the systems (LIFE.md, 3): one structure for each, filled once with the rest of the rules and the same
// for every thread after that. The values stand in configs\engine\life_measures.ltx; run/life_measures.h names them for the
// settings and says how far each may go, so nothing here is checked again. Shares are thousandths.
#pragma once

#include "Ids.h"
#include "Numbers.h"

namespace life
{
struct Night // hours of the clock, the last not among them
{
    u32 from{}, to{};
    [[nodiscard]] constexpr bool operator()(const Time at) const
    {
        const u32 clock = hour_of(at);
        return from > to ? clock >= from || clock < to : clock >= from && clock < to;
    }
};

struct FightMeasures
{
    s32 at_home{}, by_surprise{};    // of the strength
    s32 at_night{};                  // of what men hit in the dark
    s32 least_hit{}, most_hit{};     // of one in a round
    s32 for_home{};                  // more losses are borne there
    s32 pack_breaks_at{};
    s32 gives_up_to{};               // so many times stronger: whoever can speak lays down his arms
    s32 overrun{};                   // of the others' strength: whoever has less calls for help
    u32 most_rounds{};
    u32 shots{};                     // of each in a round, what counts of them
    Time shaken{}, driven_off{};     // people and packs keep away
    Time short_rest{}, help_stays{};
    Night night{};
};

struct CompanyMeasures
{
    Time moment{};                   // until whoever was interrupted is asked what he wants
    Time fright{};                   // at the place it ran to
    Time ask_again{};                // a script, or those who have not come yet
    Time stuck{};                    // whoever has neither a home nor a way there
    Time watched{};                  // a walk of the game, until it is told once more
    Time parting{};                  // after a hazard, until the shelter is left
    Time first_stay{};               // of newcomers in their new home
    Time held_for{};                 // of a captive nobody comes for
    Night night{};
    u32 near_enough{};               // metres: whoever has no more left goes on in the dark
    u32 within_place{};              // metres
    u32 longest_pause{};             // it doubles from an hour on
    u32 longest_watch{}, longest_hold{}; // hours more, while nobody comes for a post or a stake
    u32 tries_again{};               // whose goal was taken
    s32 calmed{};                    // the fear of a place a patrol has walked through
    s32 thanks{};                    // to a guide
    s32 in_vain{};                   // of what an errand gives, when nothing came of it
    s32 worth[Limits::steps]{};      // of a man in a fight, by his step
    s32 grades[3]{};                 // of beasts
    s32 hurt{};                      // what a wounded man is worth of a sound one
};

struct MeetingMeasures
{
    Night night{};
    s32 seen_by_day{}, seen_by_night{}, seen_by_its_lamp{}, seen_for_each{};
    s32 owes{}, likes{}, hates{};    // what a tie is worth from which on it decides
    s32 hopeless{};                  // so much stronger, and whoever can speak does not fight
    s32 surest{};
    Time a_word{}, in_passing{}, wary{}, to_part{};
};

struct ChoiceMeasures
{
    s32 factor_least{}, factor_most{};
    Time half_way{};                 // a way of so long is worth half
    Time fields_full{};              // after an emission
    Time looked_for{};               // whoever is missing
    Time parting{};                  // after a hazard, until the shelter is left
    s32 clearly_enough{};            // of the strength of a pack for a hunt
    Night night{};
    u32 camp_within{};               // metres
    u32 unloved{};                   // metres a home is worth that has neither a mark nor an owner of theirs
    s32 frightful{};                 // nobody camps there
};

struct FactionMeasures
{
    Time look{};                     // between two looks at an assault
    Time dawn{};                     // of the day: an assault begins
    Time longest_campaign{}, raid_rest{}, changed_lately{};
    Time assault_stays{}, watch{};
    u32 measured_by{};               // people: the faction every fact of a war is measured by
    s32 drift_bound{};               // in ten days; it falls by a tenth a day
    s32 drift_told{}, drift_back{};
    u32 orders_a_day{};
    u32 stakes_looked_at{};          // by a council before it gives up for the day
    u32 ring{};                      // metres of one of the rings of influence
    u32 meets_them{};                // metres a guide goes to newcomers
    u32 most_tries{};
    // Of the strength of those who live at a stake: what is gathered against it, and with how little nobody sets out.
    s32 gathers{}, gathers_least{}, weaker_neighbour{};
};

struct HazardMeasures
{
    Time scripts_silent{};           // they said that it rages and never that it is over
    Time parting{};                  // for guests of one shelter to leave each other in peace
    s32 under_a_roof{};              // of the harm: in a camp that is no shelter
    s32 ran_for_it{};                // with a shelter within reach while it raged
    s32 suit[Limits::steps]{};       // of the harm, by the step of whoever wears it
    u32 weight{};                    // of its entry in the journal
};

struct BeastMeasures
{
    Time between_rare{};             // of one family, in the whole Zone
    Time fright{};                   // of fire and losses
    s32 frightful{};                 // fear of a place at which a pack leaves it
    s32 outmatched{};                // so much stronger than whoever is there it has to be to come for them
    s32 large{};                     // of its worth: no beast for beginners, and no quick end
};

struct PlaceMeasures
{
    Time news_half{};                // so fast what is known at a place grows old
    Time blood_dries{};              // so long a place counts as emptied by a fight
    Time lines_wait{};               // for the birth lines of a place to name somebody
    Time on_the_way{};               // at most, for whoever comes for a role
    Time role_given_up{};
    Time comes_least{}, comes_most{}; // whoever takes a role sets out
    s32 fear_most{};
};

struct ShiftMeasures
{
    Time owl{};                      // a night owl lives that much later
    Time soon{};                     // a part of the day that ends sooner is over for whoever chooses now
    Time handover{};                 // the next man is on his way to the post
    Time longer{};                   // nobody has come: the watch goes on
    Time good_sleep{};
    Time woken_after{};              // a sleeper may be called to a post
    Time shelter_most{};
    Night night{};
    s32 tired{};                     // of the need of rest: he is not called any more
};

struct PeopleMeasures
{
    s32 friendship{};                // of a tie: a friend from here on, a foe below minus it
    s32 loyal{};                     // of a trait: who comes for his friend
    s32 of_evenings{};               // evenings alone make nobody a closer friend
    s32 hurt_below{};                // health at which somebody the core meets counts as wounded
    u32 night_owls{};                // one in so many
    u32 dream_days{};                // before character may bend it
};

struct StoreMeasures
{
    s32 most_held{};                 // of the intended store: there the index of supply is at its greatest
    s32 least_index{}, most_index{}, index_step{};
    s32 landed_a_day{};              // of a day's need, that comes from outside in a day at most
    s32 leaves_a_day{};              // of the artefacts a base holds
    s32 scarcity{};                  // on a price where the index is at its least
    s32 kept_back{};                 // of its own store a base keeps before it sends anything to another
    u32 meals{}, dressings{}, loads_of_rounds{}; // for the way
};

struct JournalMeasures
{
    Time remembered_offer{};         // how long the giver can say why it is no more
    Time pursued{};
    u32 offers_a_day{};              // new ones at a base
    s32 friendship{};                // the least tie of one who asks after another
};

struct AirMeasures
{
    Time asks_again{};
    Time kept_after{};               // a call that was met: whoever comes late is told so
    Time call_least{}, call_most{};
    Time mourned{};
    Time remembered_offer{};         // why it is no more, for whoever asks
    s32 friendship{};
    s32 liking{};                    // of a tie: his death is a loss
    u32 near_lair{};                 // metres
    s32 price_by_word{};             // of what a base gives for it, which leaves something to the buyer
};

struct RoadMeasures
{
    s32 wounded{}, loaded{};         // of the usual pace
    u32 fear_of_danger{};            // a stretch costs its length times 1 + 4 danger
    u32 on_the_level{};              // what happened elsewhere on a level counts this many times less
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
