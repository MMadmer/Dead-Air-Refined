// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The mods: those on the disk and the catalog of the Mod Browser, one list and one page for both
// (docs/dead-air/MOD_UPDATES.md 4, docs/dead-air/MOD_CATALOG.md 14). Its source stands beside it (Mods.cpp): the
// modules and their services are below the game.

#pragma once

#include "xrInterface/Model/Services.h"

namespace ui
{
enum class ModTone : u8
{
    Quiet,
    Good,
    News,
    Warn,
    Bad,
};

// What stands in the corner of a mod's picture: the one thing that matters most about it now.
enum class ModSign : u8
{
    None,
    Official,
    Installed, // in the browser
    Update,
    Loading,
    Restart, // something of it waits for the next start
    Removal,
    Off,
    Unfit, // it lacks a mod it needs, or does not go with one that is on
    Blocked,
    Refused,
    Failed,
};

struct ModView
{
    xr_string id, name, author;
    xr_string picture; // a texture; none: the first letter of the name stands for it
    xr_string tags; // ready to show
    ModSign sign{ModSign::None};
    bool installed{};
    bool works{true}; // in this session
    bool enabled{true}; // from the next start on
    bool switches{}; // the player may turn it on and off
    bool loading{};
    u32 percent{};
    u32 rating{}; // hundredths of a star; 0: nobody rated it

    [[nodiscard]] const xr_string& key() const { return id; }
    bool operator==(const ModView&) const = default;
};

// What the main button of the page does.
enum class ModAct : u8
{
    None,
    Install,
    Update,
    Retry,
    Keep, // the removal is taken back
    Stop,
};

struct ModPage
{
    static constexpr size_t Links = 7; // XMS::LinkKind

    xr_string id, name, author, version, mode, tags, description, picture;
    xr_string news; // the version that waits; none: there is none
    ModSign sign{ModSign::None};
    bool installed{}, enabled{true}, switches{}, removes{};

    ModAct act{ModAct::None};
    bool ready{}; // it can be done now

    xr_string status; // ready to show
    ModTone tone{ModTone::Quiet};
    bool loading{};
    DownloadView load;

    bool listed{}; // in the browser: it has a rating, reviews and what VirusTotal says
    u32 rating{}, votes{};
    xr_string verdict; // of VirusTotal, ready to show
    ModTone shield{ModTone::Quiet};
    bool checking{};
    bool reviewable{}; // the player may write of it

    bool network{}; // its code works with the network
    xr_string links[Links]; // addresses; none: it names no such page

    bool operator==(const ModPage&) const = default;
};

struct ReviewView
{
    size_t number{};
    u32 stars{};
    xr_string head, text; // ready to show

    [[nodiscard]] size_t key() const { return number; }
    bool operator==(const ReviewView&) const = default;
};

struct ModTag
{
    xr_string id, name;
    bool on{};
    bool any{}; // there are mods of it

    [[nodiscard]] const xr_string& key() const { return id; }
    bool operator==(const ModTag&) const = default;
};

enum class ModOrder : u8
{
    Load, // as they are loaded
    Relevance,
    Rating,
    Newest,
    Name,
    Count,
};

enum class CatalogState : u8
{
    Loading,
    Ready,
    Stored, // it did not come: the copy of the last time
    Missing, // it did not come, and there is no copy
};

// What a question about a mod shows.
struct ModOffer
{
    xr_string id, name, picture, version;
    u64 bytes{};
    bool network{};
    xr_string doubt; // what VirusTotal suspects, ready to show
};

struct Mods final : Model
{
    Field<bool> browser{*this}; // which of the two lists is open
    Field<CatalogState> catalog{*this};
    Field<xr_string> trouble{*this}; // why the catalog did not come and what to do, ready to show
    List<ModView> mods{*this};
    Field<bool> filtered{*this}; // by words or tags
    Field<xr_string> query{*this};
    Field<ModOrder> order{*this};
    List<ModTag> tags{*this};

    Field<ModPage> page{*this}; // of the chosen mod; of no id: there is nothing to choose
    List<ReviewView> reviews{*this};
    Field<xr_string> reviews_note{*this}; // in place of the reviews, ready to show

    Field<u32> updates{*this}; // how many can be taken
    Field<bool> restart{*this}; // all that was asked for is here, the game may start again
    Field<bool> protection{*this};
    Field<bool> protection_locked{*this}; // a mod of the browser is on
    Field<bool> any_version{*this}; // releases made for other versions of the game are taken

    Command<> open; // the window: a check that failed gets another go
    Command<bool> browse;
    Command<> refresh; // the catalog
    Command<const xr_string&> search;
    Command<ModOrder> sort;
    Command<const xr_string&> tag; // on or off
    Command<> untag;
    Command<const xr_string&> choose;
    Command<const xr_string&> look; // it is in sight: its picture is wanted

    Command<const xr_string&> install, update, stop, keep, remove;
    Command<> update_all;
    Command<const xr_string&, bool> enable;
    Command<bool> protect, take_any_version;
    Command<const xr_string&, size_t> follow_link;
    Command<const xr_string&> check, report; // VirusTotal
    Command<const xr_string&> set_key;
    Query<bool> has_key;
    Command<> start_again;
    Command<> start_later;

    Query<ModOffer, const xr_string&> offer;
    Query<xr_vector<ModOffer>> offers; // of all that can be updated
};
Mods& mods();

struct ModReview final : Model
{
    static constexpr size_t Shortest = 30, Longest = 2000, LongestName = 32; // characters

    Field<bool> busy{*this};
    Field<bool> sent{*this};
    Field<xr_string> failure{*this}; // ready to show

    Command<> begin;
    Command<const xr_string& /*id*/, u32 /*stars*/, const xr_string& /*text*/, const xr_string& /*name*/> send;
};
ModReview& mod_review();

// A text of a manifest as the interface shows it: a string id is translated, UTF-8 is brought to the page of the
// letters.
xr_string ModText(const xr_string& text);
} // namespace ui
