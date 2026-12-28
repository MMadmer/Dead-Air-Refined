// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the services of the program tell the player: a release of the game, a new line of it, the files the installation
// lacks and the report of an error. Nothing here is of the game itself, so the sources stand beside the models
// (Services.cpp).

#pragma once

#include "xrInterface/Model/ViewModel.h"

namespace ContentService
{
struct Snapshot;
}
namespace UpdateService
{
struct Snapshot;
}

namespace ui
{
// How far a download went. The same within one per cent: what shows it changes a hundred times at the most.
struct DownloadView
{
    u32 percent{};
    u64 done{}, total{}; // bytes

    DownloadView() = default;
    DownloadView(u64 got, u64 whole);

    bool operator==(const DownloadView& other) const { return percent == other.percent && total == other.total; }
};

// "3.2 MB", or kilobytes for what is small enough to read as nothing.
xr_string SizeText(u64 bytes);

enum class UpdateStage : u8
{
    None,
    Offer,
    Loading,
    Ready,
    Failed, // the download, or the start of the program that installs it
};

// An update within the installed line.
struct Release final : Model
{
    Field<UpdateStage> stage{*this};
    Field<xr_string> version{*this}, theme{*this}, changes{*this}; // ready to show
    Field<DownloadView> load{*this};
    Field<xr_string> failure{*this}; // ready to show

    Command<> download;
    Command<> stop; // the download; it is offered again
    Command<> apply; // the game quits, the update is installed and the game starts again
    Command<> dismiss;

    void Fill(const UpdateService::Snapshot& snapshot);
};
Release& release();

// A release of a higher line: it is downloaded from its page and installed apart.
struct MajorRelease final : Model
{
    Field<xr_string> version{*this}, theme{*this}, changes{*this};
    Field<bool> notice{*this, true}; // such releases are told of

    Command<> open;
    Command<> dismiss;
    Command<bool> notify;

    void Fill(const UpdateService::Snapshot& snapshot);
};
MajorRelease& major_release();

enum class ContentStage : u8
{
    Offer, // some files are missing
    Checking,
    Loading,
    Installing,
    Ready, // installed; the game has to start again to use them
    Failed,
    Lost, // what the installation consists of is not known: it is installed anew
};

// The files the installation declares and does not have.
struct ContentFiles final : Model
{
    Field<ContentStage> stage{*this};
    Field<u64> missing{*this}; // bytes, at the most; 0: not known
    Field<DownloadView> load{*this}; // of a lack of room: how much of what is needed is free
    Field<xr_string> failure{*this}; // ready to show

    Command<> repair;
    Command<> restart;
    Command<> quit;

    void Fill(const ContentService::Snapshot& snapshot);
};
ContentFiles& content_files();

enum class ServerState : u8
{
    Asked, // no answer yet
    Works,
    Down,
};

struct BugReport final : Model
{
    static constexpr u32 TitleLeast = 5, DescriptionLeast = 20;

    Field<ServerState> server{*this};
    Field<xr_string> crash{*this}; // the report of a crash that goes with the words; none: the player writes by himself
    Field<bool> busy{*this}; // it is being made or is on its way
    Field<bool> sent{*this};
    Field<xr_string> failure{*this}; // ready to show

    Command<> begin; // the form is opened
    Command<const xr_string& /*title*/, const xr_string& /*description*/, bool /*with a dump*/> send;
    Command<> end; // it is closed; a crash is not told of again
};
BugReport& bug_report();
} // namespace ui
