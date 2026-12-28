// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Lessons.h"

#include "xrCore/Text/PathParts.h"
#include "xrUICore/Static/UIPadGlyph.h"
#include "xrUICore/XML/xrUIXmlParser.h"

int g_ui_lessons = 1;

namespace
{
// Seconds.
constexpr float facts_apart = 0.25f;
constexpr float cards_apart = 20.f;
constexpr float same_card_apart = 300.f;

xr_vector<int> actions_of(pcstr names)
{
    xr_vector<int> actions;
    string64 name;
    for (int i = 0, count = names ? _GetItemCount(names, ' ') : 0; i < count; ++i)
    {
        const EGameActions action = ActionNameToId(_GetItem(names, i, name, ' '), true);
        if (action != kNOTBINDED)
            actions.push_back(int(action));
        else
            Msg("! [ui] ui_lessons: there is no action [%s]", name);
    }
    return actions;
}

void read_lessons(pcstr file, xr_vector<ui::Lesson>& rows)
{
    CUIXml xml;
    if (!xml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, file, false))
        return;
    for (int i = 0, count = xml.GetNodesNum(xml.GetRoot(), "lesson"); i < count; ++i)
    {
        const auto text = [&](pcstr name) { return shared_str(xml.ReadAttrib("lesson", i, name, "")); };
        ui::Lesson row;
        row.id = text("id");
        if (row.id.empty())
            continue;
        row.title = text("title");
        row.words = text("words");
        row.pad_words = text("pad_words");
        row.sign = text("sign");
        row.picture = text("picture");
        row.actions = actions_of(xml.ReadAttrib("lesson", i, "action", nullptr));
        row.pad_actions = actions_of(xml.ReadAttrib("lesson", i, "pad_action", nullptr));
        row.when = text("when");
        row.learnt = text("learnt");
        row.shows = xml.ReadAttribInt("lesson", i, "shows", row.shows);
        row.seconds = xml.ReadAttribFlt("lesson", i, "seconds", row.seconds);

        const auto it = std::ranges::find(rows, row.id, &ui::Lesson::id);
        if (it != rows.end())
            *it = std::move(row);
        else
            rows.push_back(std::move(row));
    }
}
} // namespace

ui::Lessons& ui::lessons()
{
    static Lessons model;
    return model;
}

int ui::lesson_key(int action)
{
    if (action < 0)
        return 0;
    if (UIPadGlyph::InUse())
        return GetActionDik(EGameActions(action), 2);
    const int key = GetActionDik(EGameActions(action), 0);
    return key ? key : GetActionDik(EGameActions(action), 1);
}

namespace ui
{
void Lessons::Load()
{
    m_rows.clear();
    read_lessons("ui_lessons.xml", m_rows);
    FS_FileSet files;
    string_path mask;
    strconcat(mask, UI_PATH, DELIMITER "ui_lessons_*.xml");
    FS.file_list(files, "$game_config$", FS_ListFiles, mask);
    for (const auto& file : files)
        read_lessons(file.name.c_str() + PathParts(file.name).folder.size(), m_rows);

    card.Set(std::nullopt);
    m_pauses.clear();
    m_asked = nullptr;
    m_next = m_clear = 0.f;
    m_over = false;
}

const Lesson* Lessons::Find(const shared_str& id) const
{
    const auto it = std::ranges::find(m_rows, id, &Lesson::id);
    return it != m_rows.end() ? &*it : nullptr;
}

int Lessons::TimesShown(const shared_str& id) const
{
    const auto it = std::ranges::find(m_memory, id, &Memory::id);
    return it != m_memory.end() ? it->shown : 0;
}

bool Lessons::Learnt(const shared_str& id) const { return TimesShown(id) == Done; }

bool Lessons::Open(const Lesson& row) const
{
    const int shown = TimesShown(row.id);
    return shown != Done && shown < row.shows;
}

void Lessons::Remember(const shared_str& id, int shown)
{
    if (const auto it = std::ranges::find(m_memory, id, &Memory::id); it != m_memory.end())
        it->shown = shown;
    else
        m_memory.push_back({id, shown});
    m_over = false;
}

void Lessons::Learn(const shared_str& id)
{
    if (!Learnt(id))
        Remember(id, Done);
}

void Lessons::Forget()
{
    m_memory.clear();
    m_pauses.clear();
    m_over = false;
}

bool Lessons::Show(const shared_str& id)
{
    const Lesson* const row = Find(id);
    if (!row || Learnt(id))
        return false;
    m_asked = id;
    m_over = false;
    return true;
}

bool Lessons::Performed(const Lesson& row, const LessonCard* shown) const
{
    if (row.learnt.size())
        return fact(row.learnt).so;
    return shown && std::ranges::any_of(shown->actions, [this](int action) { return pressed(action); });
}

// False: what the player holds has no button for it.
bool Lessons::Put(const Lesson& row, int action, float now)
{
    const bool pad = UIPadGlyph::InUse();
    LessonCard shown{row.id, row.title, pad && row.pad_words.size() ? row.pad_words : row.words, row.sign, row.picture,
        pad && !row.pad_actions.empty() ? row.pad_actions : row.actions};
    if (shown.actions.empty() && action >= 0)
        shown.actions.push_back(action);
    if (!row.actions.empty() || action >= 0)
    {
        std::erase_if(shown.actions, [](int each) { return !lesson_key(each); });
        if (shown.actions.empty())
            return false;
    }
    Remember(row.id, TimesShown(row.id) + 1);
    m_pauses.push_back({row.id, now + same_card_apart});
    m_since = now;
    card.Set(std::move(shown));
    return true;
}

void Lessons::Close(float now)
{
    card.Set(std::nullopt);
    m_clear = now + cards_apart;
}

void Lessons::Look(float now)
{
    if (card.Get())
    {
        const LessonCard& shown = *card.Get();
        const Lesson* const row = Find(shown.id);
        const bool done = row && Performed(*row, &shown);
        if (done)
            Learn(shown.id);
        if (done || !row || !g_ui_lessons || now - m_since > row->seconds || !calm())
            Close(now);
        return;
    }
    if (!g_ui_lessons || m_over || now < m_next)
        return;
    m_next = now + facts_apart;

    // What he does unasked needs no card.
    m_over = m_asked.empty();
    for (const Lesson& row : m_rows)
    {
        if (row.when.empty() || !Open(row))
            continue;
        m_over = false;
        if (row.learnt.size() && fact(row.learnt).so)
            Learn(row.id);
    }
    if (m_over || now < m_clear || !calm())
        return;

    if (m_asked.size())
    {
        const Lesson* const row = Find(m_asked);
        m_asked = nullptr;
        if (row && !Learnt(row->id) && Put(*row, row->when.size() ? fact(row->when).action : -1, now))
            return;
    }
    std::erase_if(m_pauses, [now](const Pause& pause) { return pause.until < now; });
    for (const Lesson& row : m_rows)
    {
        if (row.when.empty() || !Open(row) || std::ranges::find(m_pauses, row.id, &Pause::id) != m_pauses.end())
            continue;
        if (const LessonFact due = fact(row.when); due.so && Put(row, due.action, now))
            return;
    }
}
} // namespace ui
