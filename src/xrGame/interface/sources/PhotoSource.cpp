// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The photo mode for its window: the rows of the session in words.

#include "StdAfx.h"
#include "interface/sources/Sources.h"

#include "interface/PhotoMode.h"
#include "xrInterface/Model/Photo.h"
#include "xrLocalization/StringTable.h"
#include "xrPhoto/Look.h"
#include "xrPhoto/Session.h"

namespace sources
{
namespace
{
using photo::Row;
using photo::Session;

xr_string caption_of(pcstr id)
{
    string128 words;
    strconcat(words, "st_photo_", id);
    return StringTable().translate(words).c_str();
}

xr_string words_of(const Session& session, Row row)
{
    const Session::Words words = session.WordsOf(row);
    if (words.unit)
    {
        string128 whole;
        xr_sprintf(whole, StringTable().translate(words.unit).c_str(), words.text.c_str());
        return whole;
    }
    return words.text.starts_with("st_") ? xr_string(StringTable().translate(words.text.c_str()).c_str()) : words.text;
}

ui::PhotoRow::Kind kind_of(photo::Kind kind)
{
    switch (kind)
    {
    case photo::Kind::Scale: return ui::PhotoRow::Kind::Scale;
    case photo::Kind::Choice: return ui::PhotoRow::Kind::Choice;
    case photo::Kind::Switch: return ui::PhotoRow::Kind::Switch;
    default: return ui::PhotoRow::Kind::Act;
    }
}

void tell(ui::Photo& model)
{
    const Session* const session = PhotoMode::Session();
    if (!session)
        return;
    xr_vector<ui::PhotoRow> rows;
    for (size_t i = 0; i < size_t(Row::Count); ++i)
    {
        const Row row = Row(i);
        const photo::RowInfo& about = photo::info(row);
        if (u32(about.page) != model.page.Get() || !session->Serves(row))
            continue;
        rows.push_back({.id = u32(i), .kind = kind_of(about.kind), .caption = caption_of(about.id), .words = words_of(*session, row),
            .share = about.kind == photo::Kind::Switch ? session->ValueOf(row) : session->ShareOf(row)});
    }
    model.rows.Set(std::move(rows));
    model.panel = PhotoMode::PanelShown();
    model.shooting = session->Shooting();
    model.shots = session->Shots();
    model.standing = session->Pace() <= 0.f;
    model.pace = words_of(*session, Row::Pace);
    model.aspect = photo::g_look.aspect;
    model.guides = ui::PhotoGuides(u32(session->ValueOf(Row::Guides)));
    model.focused = photo::g_look.aperture > 0.f;
    model.focus_at = ui::PhotoPoint{photo::g_look.focus_at.x, photo::g_look.focus_at.y};
}

// A command of the session, done where there is one; what it changed is asked anew.
template <class Do>
auto of_session(Do&& act)
{
    return [act = std::forward<Do>(act)]<class... Args>(Args... args) -> pcstr {
        if (Session* const session = PhotoMode::Session())
            act(*session, args...);
        ui::photo().Expire();
        return nullptr;
    };
}
} // namespace

void attach_photo()
{
    ui::Photo& model = ui::photo();
    model.SetSource([&model] { tell(model); });
    model.pages.Set([] {
        xr_vector<shared_str> pages;
        for (size_t i = 0; i < size_t(photo::Page::Count); ++i)
        {
            string128 words;
            strconcat(words, "st_photo_page_", photo::page_id(photo::Page(i)));
            pages.emplace_back(words);
        }
        return pages;
    });
    model.choose_page.Set([&model](u32 page) -> pcstr {
        model.page = page;
        model.Expire();
        return nullptr;
    });
    model.step.Set(of_session([](Session& session, u32 row, int by) { session.Step(Row(row), by); }));
    model.set.Set(of_session([](Session& session, u32 row, float share) { session.SetShare(Row(row), share); }));
    model.act.Set(of_session([](Session& session, u32 row) { session.Act(Row(row)); }));
    model.focus.Set(of_session([](Session& session, ui::PhotoPoint point) { session.FocusAt({point.x, point.y}); }));
    model.shoot.Set(of_session([](Session& session) { session.Shoot(); }));
    model.run_or_stop.Set(of_session([](Session& session) { session.RunOrStop(); }));
    model.hasten.Set(of_session([](Session& session, int by) { session.Hasten(by); }));
    model.next_pace.Set(of_session([](Session& session) { session.NextPace(); }));
    model.reset.Set(of_session([](Session& session) { session.Reset(); }));
    model.toggle_panel.Set(of_session([](Session&) { PhotoMode::ShowPanel(!PhotoMode::PanelShown()); }));
    model.close.Set(of_session([](Session&) { PhotoMode::Close(); }));
}

void detach_photo()
{
    ui::Photo& model = ui::photo();
    model.SetSource({});
    model.pages.Set({});
    model.choose_page.Set({});
    model.step.Set({});
    model.set.Set({});
    model.act.Set({});
    model.focus.Set({});
    model.shoot.Set({});
    model.run_or_stop.Set({});
    model.hasten.Set({});
    model.next_pace.Set({});
    model.reset.Set({});
    model.toggle_panel.Set({});
    model.close.Set({});
}
} // namespace sources
