// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The sections of configs\engine\life_measures.ltx that hold the numbers of the systems (xrLife/Measures.h), by the names a
// module writes them under: which section, which key, and how far its value may go. Row is the reader of a section, or
// whoever wants to walk over the keys. Shares are thousandths here and decimals in the file.
#pragma once

#include "xrLife/Measures.h"

#include <span>

namespace LifeRules
{
// Where the engine keeps what a module writes into [life_fights].
inline xr_string engine_section(const std::string_view section)
{
    xr_string name("engine_life_measures_");
    return name.append(section.substr(std::string_view("life_").size()));
}

template <typename Run>
void each_measures(life::Measures& all, const Run& run)
{
    run("life_fights", all.fights);
    run("life_companies", all.companies);
    run("life_meetings", all.meetings);
    run("life_choice", all.choice);
    run("life_factions", all.factions);
    run("life_hazards", all.hazards);
    run("life_beasts", all.beasts);
    run("life_places", all.places);
    run("life_shifts", all.shifts);
    run("life_people", all.people);
    run("life_stores", all.stores);
    run("life_journal", all.journal);
    run("life_air", all.air);
    run("life_roads", all.roads);
}

template <typename Row>
void list_measures(Row& row, life::FightMeasures& m)
{
    using namespace life;
    row.share("at_home", m.at_home, 100, 10000);
    row.share("by_surprise", m.by_surprise, 100, 10000);
    row.share("at_night", m.at_night, 0, 2000);
    row.share("least_hit", m.least_hit, 0, 400);
    row.share("most_hit", m.most_hit, 400, 1000);
    row.share("for_home", m.for_home, 0, 1000);
    row.share("pack_breaks_at", m.pack_breaks_at, 100, 1000);
    row.share("gives_up_to", m.gives_up_to, 1000, 100000);
    row.share("overrun", m.overrun, 0, 1000);
    row.count("most_rounds", m.most_rounds, 1, 200);
    row.count("shots", m.shots, 0, 100);
    row.time("shaken", m.shaken, 0, 30 * day);
    row.time("driven_off", m.driven_off, 0, 30 * day);
    row.time("short_rest", m.short_rest, 5 * minute, day);
    row.time("help_stays", m.help_stays, 10 * minute, 5 * day);
    row.night("night", m.night);
}

template <typename Row>
void list_measures(Row& row, life::CompanyMeasures& m)
{
    using namespace life;
    row.time("moment", m.moment, minute, 30 * minute);
    row.time("fright", m.fright, 10 * minute, 5 * day);
    row.time("ask_again", m.ask_again, 5 * minute, day);
    row.time("stuck", m.stuck, 10 * minute, 5 * day);
    row.time("watched", m.watched, 10 * minute, 2 * day);
    row.time("parting", m.parting, minute, 12 * hour);
    row.time("first_stay", m.first_stay, 10 * minute, 10 * day);
    row.time("held_for", m.held_for, hour, 60 * day);
    row.night("night", m.night);
    row.count("near_enough", m.near_enough, 0, 5000);
    row.count("within_place", m.within_place, 10, 1000);
    row.count("longest_pause", m.longest_pause, 1, 6);
    row.count("longest_watch", m.longest_watch, 0, 72);
    row.count("longest_hold", m.longest_hold, 0, 72);
    row.count("tries_again", m.tries_again, 0, 5);
    row.share("calmed", m.calmed, -2000, 0);
    row.count("thanks", m.thanks, 0, 100);
    row.share("in_vain", m.in_vain, 0, 1000);
    row.shares_of("worth", std::span<s32>(m.worth), 100, 20000);
    row.shares_of("grades", std::span<s32>(m.grades), 100, 20000);
    row.share("hurt", m.hurt, 0, 1000);
}

template <typename Row>
void list_measures(Row& row, life::MeetingMeasures& m)
{
    using namespace life;
    row.night("night", m.night);
    row.share("seen_by_day", m.seen_by_day, 0, 1000);
    row.share("seen_by_night", m.seen_by_night, 0, 1000);
    row.share("seen_by_its_lamp", m.seen_by_its_lamp, 0, 1000);
    row.share("seen_for_each", m.seen_for_each, 0, 1000);
    row.count("owes", m.owes, 1, 100);
    row.count("likes", m.likes, 1, 100);
    row.count("hates", m.hates, 1, 100);
    row.share("hopeless", m.hopeless, 1000, 100000);
    row.share("surest", m.surest, 100, 1000);
    row.time("a_word", m.a_word, minute, 2 * hour);
    row.time("in_passing", m.in_passing, 5 * minute, day);
    row.time("wary", m.wary, 0, 10 * day);
    row.time("to_part", m.to_part, 5 * minute, day);
}

template <typename Row>
void list_measures(Row& row, life::ChoiceMeasures& m)
{
    using namespace life;
    row.share("factor_least", m.factor_least, 1, 1000);
    row.share("factor_most", m.factor_most, 1000, 5000);
    row.time("half_way", m.half_way, minute, 5 * day);
    row.time("fields_full", m.fields_full, 0, 30 * day);
    row.time("looked_for", m.looked_for, 0, 60 * day);
    row.time("parting", m.parting, 0, 12 * hour);
    row.share("clearly_enough", m.clearly_enough, 0, 1500);
    row.night("night", m.night);
    row.count("camp_within", m.camp_within, 0, 5000);
    row.count("unloved", m.unloved, 0, 20000);
    row.share("frightful", m.frightful, 50, 5000);
}

template <typename Row>
void list_measures(Row& row, life::FactionMeasures& m)
{
    using namespace life;
    row.time("look", m.look, 5 * minute, 6 * hour);
    row.time("dawn", m.dawn, 0, day - minute);
    row.time("longest_campaign", m.longest_campaign, day, 90 * day);
    row.time("raid_rest", m.raid_rest, 0, 60 * day);
    row.time("changed_lately", m.changed_lately, 0, 60 * day);
    row.time("assault_stays", m.assault_stays, hour, 5 * day);
    row.time("watch", m.watch, hour, 5 * day);
    row.count("measured_by", m.measured_by, 1, 1000);
    row.count("drift_bound", m.drift_bound, 10, 5000);
    row.count("drift_told", m.drift_told, 1, 1000);
    row.count("drift_back", m.drift_back, 0, 1000);
    row.count("orders_a_day", m.orders_a_day, 1, 20);
    row.count("stakes_looked_at", m.stakes_looked_at, 1, 64);
    row.count("ring", m.ring, 100, 10000);
    row.count("meets_them", m.meets_them, 0, 20000);
    row.count("most_tries", m.most_tries, 1, 20);
    row.share("gathers", m.gathers, 100, 10000);
    row.share("gathers_least", m.gathers_least, 100, 10000);
    row.share("weaker_neighbour", m.weaker_neighbour, 100, 10000);
}

template <typename Row>
void list_measures(Row& row, life::HazardMeasures& m)
{
    using namespace life;
    row.time("scripts_silent", m.scripts_silent, 10 * minute, 2 * day);
    row.time("parting", m.parting, 10 * minute, 12 * hour);
    row.share("under_a_roof", m.under_a_roof, 0, 1000);
    row.share("ran_for_it", m.ran_for_it, 0, 1000);
    row.shares_of("suit", std::span<s32>(m.suit), 0, 5000);
    row.count("weight", m.weight, 0, 100);
}

template <typename Row>
void list_measures(Row& row, life::BeastMeasures& m)
{
    using namespace life;
    row.time("between_rare", m.between_rare, 0, 60 * day);
    row.time("fright", m.fright, 0, 30 * day);
    row.share("frightful", m.frightful, 50, 5000);
    row.share("outmatched", m.outmatched, 100, 20000);
    row.share("large", m.large, 1000, 100000);
}

template <typename Row>
void list_measures(Row& row, life::PlaceMeasures& m)
{
    using namespace life;
    row.time("news_half", m.news_half, hour, 60 * day);
    row.time("blood_dries", m.blood_dries, 0, 30 * day);
    row.time("lines_wait", m.lines_wait, hour, 30 * day);
    row.time("on_the_way", m.on_the_way, day, 30 * day);
    row.time("role_given_up", m.role_given_up, day, 90 * day);
    row.time("comes_least", m.comes_least, 10 * minute, day);
    row.time("comes_most", m.comes_most, day, 10 * day);
    row.share("fear_most", m.fear_most, 500, 5000);
}

template <typename Row>
void list_measures(Row& row, life::ShiftMeasures& m)
{
    using namespace life;
    row.time("owl", m.owl, 0, 12 * hour);
    row.time("soon", m.soon, 0, hour);
    row.time("handover", m.handover, minute, hour);
    row.time("longer", m.longer, 5 * minute, 6 * hour);
    row.time("good_sleep", m.good_sleep, 0, 12 * hour);
    row.time("woken_after", m.woken_after, 0, 12 * hour);
    row.time("shelter_most", m.shelter_most, 2 * hour, 2 * day);
    row.night("night", m.night);
    row.share("tired", m.tired, 0, 1000);
}

template <typename Row>
void list_measures(Row& row, life::PeopleMeasures& m)
{
    row.count("friendship", m.friendship, 1, 100);
    row.count("loyal", m.loyal, -100, 100);
    row.count("of_evenings", m.of_evenings, 0, 100);
    row.count("hurt_below", m.hurt_below, 0, 100);
    row.count("night_owls", m.night_owls, 1, 1000);
    row.count("dream_days", m.dream_days, 1, 1000);
}

template <typename Row>
void list_measures(Row& row, life::StoreMeasures& m)
{
    row.share("most_held", m.most_held, 1000, 10000);
    row.share("least_index", m.least_index, 100, 900);
    row.share("most_index", m.most_index, 1000, 3000);
    row.share("index_step", m.index_step, 0, 1000);
    row.share("landed_a_day", m.landed_a_day, 0, 100000);
    row.share("leaves_a_day", m.leaves_a_day, 0, 1000);
    row.share("scarcity", m.scarcity, 0, 5000);
    row.share("kept_back", m.kept_back, 0, 1000);
    row.count("meals", m.meals, 0, 20);
    row.count("dressings", m.dressings, 0, 20);
    row.count("loads_of_rounds", m.loads_of_rounds, 0, 20);
}

template <typename Row>
void list_measures(Row& row, life::JournalMeasures& m)
{
    using namespace life;
    row.time("remembered_offer", m.remembered_offer, hour, 30 * day);
    row.time("pursued", m.pursued, hour, 90 * day);
    row.count("offers_a_day", m.offers_a_day, 0, 20);
    row.count("friendship", m.friendship, 1, 100);
}

template <typename Row>
void list_measures(Row& row, life::AirMeasures& m)
{
    using namespace life;
    row.time("asks_again", m.asks_again, 5 * minute, day);
    row.time("kept_after", m.kept_after, 10 * minute, 10 * day);
    row.time("call_least", m.call_least, 10 * minute, day);
    row.time("call_most", m.call_most, day, 10 * day);
    row.time("mourned", m.mourned, hour, 60 * day);
    row.time("remembered_offer", m.remembered_offer, hour, 30 * day);
    row.count("friendship", m.friendship, 1, 100);
    row.count("liking", m.liking, 1, 100);
    row.count("near_lair", m.near_lair, 100, 20000);
    row.share("price_by_word", m.price_by_word, 50, 2000);
}

template <typename Row>
void list_measures(Row& row, life::RoadMeasures& m)
{
    row.share("wounded", m.wounded, 100, 1000);
    row.share("loaded", m.loaded, 100, 1000);
    row.count("fear_of_danger", m.fear_of_danger, 0, 50);
    row.count("on_the_level", m.on_the_level, 1, 100);
}
} // namespace LifeRules
