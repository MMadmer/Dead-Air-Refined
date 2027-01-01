// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Stage/Screens.h"

#include "xrInterface/Views/Services/UIBugReportWnd.h"
#include "xrInterface/Views/Services/UIContentWnd.h"
#include "xrInterface/Views/Services/UIFirstChoicesWnd.h"
#include "xrInterface/Views/Services/UIMajorUpdateWnd.h"
#include "xrInterface/Views/Services/UIModsDialogs.h"
#include "xrInterface/Views/Services/UIModsWnd.h"
#include "xrInterface/Views/Services/UIUpdateWnd.h"
#include "xrServices/ContentService.h"
#include "xrServices/UpdateService.h"
#include "xrUICore/XML/xrUIXmlParser.h"

namespace
{
constexpr u64 screens_mebibyte = 1024 * 1024;

template <class Window, class Snapshot>
CUIWindow* screens_preview(const Snapshot& snapshot)
{
    auto* window = xr_new<Window>();
    if (!window->Init())
    {
        xr_delete(window);
        return nullptr;
    }
    window->Preview(snapshot);
    window->Show(true);
    return window;
}

UpdateService::Snapshot screens_release(UpdateService::State state)
{
    auto texts = std::make_shared<UpdateService::Texts>();
    texts->version = texts->majorVersion = "1.8.0";
    UpdateService::Notes& notes = texts->notes.emplace_back();
    notes.theme = "A release";
    for (int i = 0; i < 24; ++i)
        notes.changes += "- A change of the release, told in as many words as it takes to go on to the next line\\n";
    texts->majorNotes = texts->notes;

    UpdateService::Snapshot snapshot;
    snapshot.state = state;
    snapshot.texts = std::move(texts);
    snapshot.downloadedBytes = 400 * screens_mebibyte;
    snapshot.totalBytes = 730 * screens_mebibyte;
    return snapshot;
}

CUIWindow* screens_update()
{
    return screens_preview<CUIUpdateWnd>(screens_release(UpdateService::State::Available));
}

CUIWindow* screens_update_loading()
{
    return screens_preview<CUIUpdateWnd>(screens_release(UpdateService::State::Downloading));
}

CUIWindow* screens_update_failed()
{
    UpdateService::Snapshot snapshot = screens_release(UpdateService::State::DownloadFailed);
    snapshot.spaceRequired = 1900 * screens_mebibyte;
    snapshot.spaceFree = 600 * screens_mebibyte;
    return screens_preview<CUIUpdateWnd>(snapshot);
}

CUIWindow* screens_major() { return screens_preview<CUIMajorUpdateWnd>(screens_release(UpdateService::State::Idle)); }

CUIWindow* screens_first_choices()
{
    auto* window = xr_new<CUIFirstChoicesWnd>();
    if (!window->Init())
    {
        xr_delete(window);
        return nullptr;
    }
    window->Show(true);
    return window;
}

CUIWindow* screens_content()
{
    ContentService::Snapshot snapshot;
    snapshot.state = ContentService::State::Incomplete;
    snapshot.missingBytes = 412 * screens_mebibyte;
    return screens_preview<CUIContentWnd>(snapshot);
}

CUIWindow* screens_content_failed()
{
    ContentService::Snapshot snapshot;
    snapshot.state = ContentService::State::Incomplete;
    snapshot.missingBytes = 412 * screens_mebibyte;
    snapshot.failure = ContentService::Failure::Space;
    snapshot.spaceRequired = 2100 * screens_mebibyte;
    snapshot.spaceFree = 1300 * screens_mebibyte;
    return screens_preview<CUIContentWnd>(snapshot);
}

template <bool Failed>
CUIWindow* screens_bug_report()
{
    static ui::BugReport model;
    model.server = Failed ? ui::ServerState::Down : ui::ServerState::Works;
    model.failure = Failed ? xr_string("The report was not taken") : xr_string();
    auto* window = xr_new<CUIBugReportWnd>(model);
    if (!window->Init())
    {
        xr_delete(window);
        return nullptr;
    }
    window->CUIDialogWnd::Show(true);
    return window;
}

void screens_fill(ui::Mods& model, bool browser)
{
    using ui::ModSign;
    xr_vector<ui::ModView> mods;
    for (u32 i = 0; i < 40; ++i)
    {
        ui::ModView& mod = mods.emplace_back();
        mod.id = "mod_" + xr_string(std::to_string(i).c_str());
        mod.name = "A mod " + xr_string(std::to_string(i).c_str());
        mod.author = "An author";
        mod.sign = ModSign(i % (u32(ModSign::Failed) + 1));
        mod.installed = !browser;
        mod.works = mod.sign != ModSign::Off;
        mod.switches = !browser;
        mod.loading = mod.sign == ModSign::Loading;
        mod.percent = 40;
        mod.tags = "Official, Story, Quests, Places, Weapons";
        mod.rating = 470;
    }

    ui::ModPage page;
    page.id = mods.front().id;
    page.name = "A mod with a name that takes the whole line and the next one";
    page.author = "An author";
    page.version = "1.4.0";
    page.news = "1.5.0";
    page.mode = "The ordinary game";
    page.tags = "Official, Story, Quests, Places";
    page.status = "It is made for another version of the game and may not work with this one";
    page.tone = ui::ModTone::Warn;
    page.description = "What the author tells of it, in as many lines as it takes to be read on a page of this width.";
    page.installed = page.switches = page.removes = !browser;
    page.act = browser ? ui::ModAct::Install : ui::ModAct::Update;
    page.ready = page.listed = page.network = page.reviewable = true;
    page.rating = 470;
    page.votes = 128;
    page.shield = ui::ModTone::Good;
    for (xr_string& link : page.links)
        link = "-";

    xr_vector<ui::ReviewView> reviews;
    for (size_t i = 0; i < 12; ++i)
        reviews.push_back({i, u32(1 + i % 5), "A player, 1.4.0, 2026-11-19", "What the player says of it."});
    xr_vector<ui::ModTag> tags;
    for (const pcstr tag : {"story", "quests", "places", "weapons"})
        tags.push_back({tag, tag, false, true});

    model.browser = browser;
    model.catalog = browser ? ui::CatalogState::Stored : ui::CatalogState::Ready;
    model.order = browser ? ui::ModOrder::Relevance : ui::ModOrder::Load;
    model.mods.Set(std::move(mods));
    model.tags.Set(std::move(tags));
    model.page = page;
    model.reviews.Set(std::move(reviews));
    model.updates = 2;
    model.protection = true;
}

CUIWindow* screens_mods_over(ui::Mods& model)
{
    auto* window = xr_new<CUIModsWnd>(model);
    if (!window->Init())
    {
        xr_delete(window);
        return nullptr;
    }
    window->Show(true);
    return window;
}

template <bool Browser>
CUIWindow* screens_mods()
{
    static ui::Mods model;
    screens_fill(model, Browser);
    return screens_mods_over(model);
}

CUIWindow* screens_no_catalog()
{
    static ui::Mods model;
    model.browser = true;
    model.catalog = ui::CatalogState::Missing;
    model.trouble = "Why the catalog did not come and what the player can do about it, in as many words as that takes";
    return screens_mods_over(model);
}

// A box of the window of the mods, over nothing.
template <class Box>
Box* screens_box()
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_mods.xml", false))
        return nullptr;
    auto* box = xr_new<Box>();
    if (!box->Init(xml))
        xr_delete(box);
    else
        box->Show(true);
    return box;
}

CUIWindow* screens_question()
{
    auto* box = screens_box<CUIModsPrompt>();
    if (!box)
        return nullptr;
    CUIModsPrompt::Question question;
    question.caption = "Update 2 mods?";
    question.text = "The mods are made by other people, and what they do is on their conscience.";
    question.accept = "Update all";
    question.sign = ui::ModSign::Update;
    for (const pcstr name : {"A mod", "Another mod"})
        question.offers.push_back({name, name, {}, "1.5.0", 126 * screens_mebibyte, true, {}});
    box->Ask(std::move(question));
    return box;
}

CUIWindow* screens_review()
{
    auto* box = screens_box<CUIModsReview>();
    if (box)
        box->Fill(4, "Good.");
    return box;
}

constexpr SScreen screens_services[] = {
    {"update", "ui_update.xml", screens_update},
    {"update_loading", "ui_update.xml", screens_update_loading},
    {"update_failed", "ui_update.xml", screens_update_failed},
    {"update_major", "ui_update_major.xml", screens_major},
    {"first_choices", "ui_first_choices.xml", screens_first_choices},
    {"content", "ui_content.xml", screens_content},
    {"content_failed", "ui_content.xml", screens_content_failed},
    {"bug_report", "ui_bug_report.xml", screens_bug_report<false>},
    {"bug_report_failed", "ui_bug_report.xml", screens_bug_report<true>},
    {"mods", "ui_mods.xml", screens_mods<false>},
    {"mods_browser", "ui_mods.xml", screens_mods<true>},
    {"mods_no_catalog", "ui_mods.xml", screens_no_catalog},
    {"mods_question", "ui_mods.xml", screens_question},
    {"mods_review", "ui_mods.xml", screens_review},
};
} // namespace

extern const std::span<const SScreen> g_screens_services;
const std::span<const SScreen> g_screens_services{screens_services};
