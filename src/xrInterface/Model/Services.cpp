// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Services.h"
#include "xrInterface/Model/ItemDetails.h"

#include "xrCore/Debug/CrashReport.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrLocalization/Languages.h"
#include "xrServices/BugReportService.h"
#include "xrServices/ContentService.h"
#include "xrServices/UpdateService.h"

namespace
{
constexpr float services_mebibyte = 1024.f * 1024.f;

xr_string services_words(pcstr id) { return StringTable().translate(id).c_str(); }

xr_string services_space_words(u64 required, u64 free)
{
    const auto gibibytes = [](u64 bytes) { return ui::decimal(static_cast<float>(bytes) / (1024.f * services_mebibyte), 1); };
    return StringTable().Format("st_services_fail_space", gibibytes(required).c_str(), gibibytes(free).c_str());
}

// In the language the game would take a text of, else in any there is.
const UpdateService::Notes& services_notes(const xr_vector<UpdateService::Notes>& notes)
{
    static const UpdateService::Notes none;
    for (const xr_string& folder : Localization::order())
    {
        const xr_string code = Localization::language(folder).code;
        const auto it = std::ranges::find_if(
            notes, [&code](const UpdateService::Notes& one) { return 0 == xr_stricmp(one.language.c_str(), code.c_str()); });
        if (it != notes.end())
            return *it;
    }
    return notes.empty() ? none : notes.front();
}
} // namespace

ui::DownloadView::DownloadView(u64 got, u64 whole)
    : percent(whole ? static_cast<u32>(std::min(got, whole) * 100 / whole) : 0), done(got), total(whole)
{
}

xr_string ui::SizeText(u64 bytes)
{
    const float size = static_cast<float>(bytes);
    const bool small = size < services_mebibyte;
    return StringTable().Format(small ? "st_mods_size_kb" : "st_mods_size_mb",
        ui::decimal(size / (small ? 1024.f : services_mebibyte), 1).c_str());
}

// ---- the update -------------------------------------------------------------------------------------

void ui::Release::Fill(const UpdateService::Snapshot& snapshot)
{
    using UpdateService::State;
    switch (snapshot.state)
    {
    case State::Available: stage = UpdateStage::Offer; break;
    case State::Downloading: stage = UpdateStage::Loading; break;
    case State::Ready: stage = UpdateStage::Ready; break;
    case State::DownloadFailed:
    case State::ApplyFailed: stage = UpdateStage::Failed; break;
    default: stage = UpdateStage::None; break;
    }
    const UpdateService::Texts& texts = *snapshot.texts;
    version = texts.version;
    const UpdateService::Notes& notes = services_notes(texts.notes);
    theme = Utf8ToPage(notes.theme);
    changes = Utf8ToPage(notes.changes);
    // The size grows once the check has measured the content the new version adds.
    load = snapshot.spaceRequired ? DownloadView(snapshot.spaceFree, snapshot.spaceRequired) :
                                    DownloadView(snapshot.downloadedBytes, snapshot.totalBytes);
    if (stage != UpdateStage::Failed)
        failure = {};
    else if (snapshot.spaceRequired)
        failure = services_space_words(snapshot.spaceRequired, snapshot.spaceFree);
    else
        failure = services_words("st_update_failed");
}

ui::Release& ui::release()
{
    static Release model;
    static const bool ready = []
    {
        model.SetSource([] { model.Fill(UpdateService::GetSnapshot()); });
        // What is loaded already and only failed to start is started once more.
        model.download.Set([]() -> pcstr
        {
            if (UpdateService::GetSnapshot().state == UpdateService::State::ApplyFailed)
                return model.apply(), nullptr;
            UpdateService::StartDownload();
            model.Expire();
            return nullptr;
        });
        model.stop.Set([]() -> pcstr
        {
            UpdateService::StopDownload();
            model.Expire();
            return nullptr;
        });
        model.apply.Set([]() -> pcstr
        {
            if (UpdateService::RestartAndApply())
                Console->Execute("quit");
            model.Expire();
            return nullptr;
        });
        model.dismiss.Set([]() -> pcstr
        {
            UpdateService::Dismiss();
            model.Expire();
            return nullptr;
        });
        return true;
    }();
    (void)ready;
    return model;
}

// ---- a new line of the game -------------------------------------------------------------------------

void ui::MajorRelease::Fill(const UpdateService::Snapshot& snapshot)
{
    const UpdateService::Texts& texts = *snapshot.texts;
    version = texts.majorVersion;
    const UpdateService::Notes& notes = services_notes(texts.majorNotes);
    theme = Utf8ToPage(notes.theme);
    changes = Utf8ToPage(notes.changes);
}

ui::MajorRelease& ui::major_release()
{
    static MajorRelease model;
    static const bool ready = []
    {
        model.SetSource([]
        {
            model.Fill(UpdateService::GetSnapshot());
            // The options hold the same switch.
            model.notice = UpdateService::MajorNoticeEnabled();
        });
        model.open.Set([]() -> pcstr
        {
            UpdateService::OpenMajorReleasePage();
            return nullptr;
        });
        model.dismiss.Set([]() -> pcstr
        {
            UpdateService::DismissMajor();
            return nullptr;
        });
        model.notify.Set([](bool on) -> pcstr
        {
            UpdateService::SetMajorNoticeEnabled(on);
            model.Expire();
            return nullptr;
        });
        return true;
    }();
    (void)ready;
    return model;
}

// ---- the files of the installation ------------------------------------------------------------------

void ui::ContentFiles::Fill(const ContentService::Snapshot& snapshot)
{
    using ContentService::Failure;
    using ContentService::Stage;
    using ContentService::State;

    missing = snapshot.missingBytes;
    if (snapshot.state == State::Repaired)
        stage = ContentStage::Ready;
    else if (snapshot.state == State::Repairing)
        stage = snapshot.stage == Stage::Planning || snapshot.stage == Stage::Downloading ? ContentStage::Loading :
            snapshot.stage == Stage::Installing || snapshot.stage == Stage::Done          ? ContentStage::Installing :
                                                                                            ContentStage::Checking;
    // A download helps neither an installation without a manifest nor one whose archives are read from elsewhere.
    else if (snapshot.state == State::Recovery || (snapshot.state == State::Incomplete && !snapshot.repairable))
        stage = ContentStage::Lost;
    else if (snapshot.checking)
        stage = ContentStage::Checking;
    else
        stage = snapshot.state == State::Incomplete && snapshot.failure != Failure::None ? ContentStage::Failed :
                                                                                           ContentStage::Offer;

    const bool space = stage == ContentStage::Failed && snapshot.failure == Failure::Space;
    if (space)
        load = DownloadView(snapshot.spaceFree, snapshot.spaceRequired);
    else if (stage == ContentStage::Loading)
        load = DownloadView(snapshot.repairDone, std::max(snapshot.repairTotal, snapshot.repairDone));
    else if (stage != ContentStage::Failed) // what had arrived stays seen
        load = DownloadView();

    if (space)
        failure = services_space_words(snapshot.spaceRequired, snapshot.spaceFree);
    else if (stage == ContentStage::Failed)
        failure = services_words(snapshot.failure == Failure::Check ? "st_content_fail_check" :
                snapshot.failure == Failure::Install                ? "st_content_fail_install" :
                                                                      "st_content_fail_download");
    else if (stage != ContentStage::Ready) // the restart may have failed
        failure = {};
}

ui::ContentFiles& ui::content_files()
{
    static ContentFiles model;
    static const bool ready = []
    {
        model.SetSource([] { model.Fill(ContentService::GetSnapshot()); });
        model.repair.Set([]() -> pcstr
        {
            if (!ContentService::RepairRunning())
                ContentService::StartRepair();
            model.Expire();
            return nullptr;
        });
        // The file system read its archives at the start: what was installed since is for the next one.
        model.restart.Set([]() -> pcstr
        {
            if (ContentService::Relaunch())
                Console->Execute("quit");
            else
                model.failure = services_words("st_content_fail_restart");
            return nullptr;
        });
        model.quit.Set([]() -> pcstr
        {
            Console->Execute("quit");
            return nullptr;
        });
        return true;
    }();
    (void)ready;
    return model;
}

// ---- the report of an error -------------------------------------------------------------------------

namespace
{
// What waits for the report of the running game, which goes with the words.
struct BugWords
{
    xr_string title, description;
    bool waiting{};
};
BugWords bug_words;

void send_bug(pcstr attachment)
{
    BugReportService::Submit(bug_words.title.c_str(), bug_words.description.c_str(), attachment);
}

void refuse_bug(BugReportService::Failure failure)
{
    ui::bug_report().failure = services_words(BugReportService::Advice(failure));
}

void follow_bug()
{
    ui::BugReport& model = ui::bug_report();
    using BugReportService::Availability;
    const Availability availability = BugReportService::GetAvailability();
    model.server = availability == Availability::Available ? ui::ServerState::Works :
        availability == Availability::Checking             ? ui::ServerState::Asked :
                                                             ui::ServerState::Down;

    if (bug_words.waiting && CrashReporter::GetSession() != CrashReporter::Session::Writing)
    {
        bug_words.waiting = false;
        if (CrashReporter::GetSession() == CrashReporter::Session::Written)
            send_bug(CrashReporter::LatestReportPath());
        else
            refuse_bug(BugReportService::Failure::Dump);
    }

    const BugReportService::State state = BugReportService::GetState();
    model.busy = bug_words.waiting || state == BugReportService::State::Sending;
    if (state == BugReportService::State::Succeeded)
    {
        BugReportService::Reset();
        model.sent = true;
    }
    else if (state == BugReportService::State::Failed)
    {
        BugReportService::Reset();
        refuse_bug(BugReportService::GetFailure());
    }
}
} // namespace

ui::BugReport& ui::bug_report()
{
    static BugReport model;
    static const bool ready = []
    {
        model.SetSource(&follow_bug);
        model.begin.Set([]() -> pcstr
        {
            if (model.busy)
                return nullptr;
            BugReportService::Reset();
            BugReportService::CheckAvailability();
            model.sent = false;
            model.failure = {};
            model.Expire();
            return nullptr;
        });
        model.send.Set([](const xr_string& title, const xr_string& description, bool dump) -> pcstr
        {
            if (model.busy)
                return nullptr;
            bug_words = {title, description, false};
            model.failure = {};
            if (!dump || !model.crash->empty())
                send_bug(model.crash->c_str());
            // (One the console asked for is as good.)
            else if (CrashReporter::GetSession() == CrashReporter::Session::Writing || CrashReporter::BeginSession())
                bug_words.waiting = true;
            else
                refuse_bug(BugReportService::Failure::Dump);
            model.Expire();
            return nullptr;
        });
        model.end.Set([]() -> pcstr
        {
            if (!model.crash->empty() && !CrashReporter::MarkCrashReportHandled(model.crash->c_str()))
                Msg("! Failed to mark the crash report as handled");
            model.crash = {};
            model.sent = false;
            bug_words = {};
            return nullptr;
        });
        return true;
    }();
    (void)ready;
    return model;
}
