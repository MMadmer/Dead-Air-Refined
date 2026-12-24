// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "FontFaces.h"

#include "xrCore/Threading/TaskManager.hpp"
#include "Include/xrRender/UIRender.h"

namespace
{
constexpr u32 kPageSide = 1024; // xms_ui_text.ps knows it

xr_vector<u8> file_of_font(pcstr path)
{
    xr_vector<u8> bytes;
    if (IReader* file = FS.r_open(path))
    {
        const auto begin = static_cast<const u8*>(file->pointer());
        bytes.assign(begin, begin + file->length());
        FS.r_close(file);
    }
    return bytes;
}
} // namespace

FontFace::Letter& FontFace::At(char16_t character)
{
    std::unique_ptr<Row>& row = m_letters[character >> 8];
    if (!row)
        row = std::make_unique<Row>();
    return (*row)[character & 0xFF];
}

std::shared_ptr<FontFaces> FontFaces::Shared()
{
    static std::weak_ptr<FontFaces> shared;
    std::shared_ptr<FontFaces> faces = shared.lock();
    if (!faces)
        shared = faces = std::make_shared<FontFaces>();
    return faces;
}

FontFaces::FontFaces()
{
    string_path fn;
    if (!FS.exist(fn, "$game_config$", "dead_air_x64_fonts.ltx"))
        return;
    const CInifile ini(fn, TRUE);
    if (!ini.section_exist("font_faces"))
        return;
    for (const CInifile::Item& item : ini.r_section("font_faces").Data)
    {
        string64 face;
        float size = 0.f, baseline = 0.f;
        u32 checksum = 0;
        if (item.second.size() < sizeof(face) &&
            sscanf(item.second.c_str(), "%63[^,],%f,%f,%x", face, &size, &baseline, &checksum) == 4 && size > 0.f)
            m_traced[item.first.c_str()] = {face, size, baseline, checksum};
        else
            Msg("! [fonts] %s: [font_faces] %s is not a face, its size, its baseline and a checksum", fn, item.first.c_str());
    }
}

FontFaces::~FontFaces()
{
    bool at_work;
    {
        ScopeLock lock(&m_lock);
        m_waiting.clear();
        at_work = m_chains != 0;
    }
    if (at_work)
        TaskScheduler->Wait(*m_all);
}

FontFace* FontFaces::Open(pcstr name)
{
    const auto [it, added] = m_faces.try_emplace(name);
    if (!added)
        return it->second.get();

    string_path file, fn;
    strconcat(file, "fonts" DELIMITER, name, ".ttf");
    if (!FS.exist(fn, "$game_data$", file))
    {
        Msg("! [fonts] there is no gamedata\\%s", file);
        return nullptr;
    }
    auto face = std::make_unique<FontFace>();
    pcstr reason = nullptr;
    if (!face->m_font.Open(file_of_font(fn), reason))
    {
        Msg("! [fonts] %s cannot be read: %s", fn, reason);
        return nullptr;
    }
    // The first page is made with its shader while fonts are loaded, not in the frame of the first letter.
    if (m_pages.empty())
        AddPage();
    it->second = std::move(face);
    return it->second.get();
}

SizedFace FontFaces::OfAtlas(pcstr texture)
{
    pcstr name = texture;
    for (pcstr c = texture; *c; ++c)
        if (*c == '\\' || *c == '/')
            name = c + 1;
    const auto it = m_traced.find(name);
    if (it == m_traced.end())
        return {};

    string_path picture;
    if (!FS.exist_newest(picture, "$game_textures$", texture, {".dds", ".ktx2"}))
        return {};
    const xr_vector<u8> bytes = file_of_font(picture);
    const Traced& traced = it->second;
    if (crc32(bytes.data(), u32(bytes.size())) != traced.checksum)
        return {};
    return {Open(traced.face.c_str()), traced.size, traced.baseline};
}

void FontFaces::Want(FontFace& face, char16_t character)
{
    FontFace::Letter& letter = face.At(character);
    if (letter.state != FontFace::State::Unknown)
        return;
    letter.state = face.m_font.GlyphOf(character) ? FontFace::State::Wanted : FontFace::State::Empty;
    if (letter.state == FontFace::State::Wanted)
        m_wanted.push_back({&face, character});
}

void FontFaces::Start()
{
    {
        ScopeLock lock(&m_lock);
        m_waiting.insert(m_waiting.end(), m_wanted.rbegin(), m_wanted.rend());
        m_wanted.clear();
        if (m_chains)
            return;
        m_chains = std::max(u32(TaskScheduler->GetWorkersCount() / 4), 1u);
    }
    Task& all = TaskScheduler->CreateTask([] {});
    m_all = &all;
    for (u32 chains = m_chains; chains; --chains)
        TaskScheduler->AddTask(all, [this, &all] { DrawNext(all); });
    TaskScheduler->PushTask(all);
}

void FontFaces::DrawNext(Task& all)
{
    Drawn drawn;
    {
        ScopeLock lock(&m_lock);
        if (m_waiting.empty())
        {
            --m_chains;
            return;
        }
        drawn.wish = m_waiting.back();
        m_waiting.pop_back();
    }
    const TrueTypeFont& font = drawn.wish.face->m_font;
    GlyphOutline outline;
    font.Outline(font.GlyphOf(drawn.wish.character), outline);
    drawn.field = DrawGlyphField(outline);
    {
        ScopeLock lock(&m_lock);
        m_drawn.push_back(std::move(drawn));
    }
    m_any_drawn.store(true, std::memory_order_release);
    TaskScheduler->AddTask(all, [this, &all] { DrawNext(all); });
}

void FontFaces::Collect()
{
    xr_vector<Drawn> drawn;
    m_any_drawn.store(false, std::memory_order_relaxed);
    {
        ScopeLock lock(&m_lock);
        drawn.swap(m_drawn);
    }
    for (const Drawn& letter : drawn)
        Place(letter);
}

void FontFaces::AddPage()
{
    SheetPage& page = m_pages.emplace_back();
    xr_sprintf(page.texture, "$user$ui_text_%zu", m_pages.size() - 1);
    GEnv.UIRender->MakePage(page.texture, kPageSide);
    page.shader->create("xms_ui_text", page.texture);
}

void FontFaces::Place(const Drawn& drawn)
{
    const GlyphField& field = drawn.field;
    FontFace::Letter& letter = drawn.wish.face->At(drawn.wish.character);
    if (!field.width)
    {
        letter.state = FontFace::State::Empty;
        return;
    }

    // Shelves of letters, a texel between them; a new shelf where the row ends, a new page where the last one does.
    if (SheetPage& last = m_pages.back(); last.shelf_end + field.width > kPageSide)
    {
        last.shelf_top += last.shelf_height;
        last.shelf_height = last.shelf_end = 0;
    }
    if (m_pages.back().shelf_top + field.height > kPageSide)
        AddPage();
    SheetPage& page = m_pages.back();
    const Irect rect{int(page.shelf_end), int(page.shelf_top), int(page.shelf_end + field.width),
        int(page.shelf_top + field.height)};
    page.shelf_end += field.width + 1;
    page.shelf_height = std::max(page.shelf_height, field.height + 1);
    GEnv.UIRender->UpdatePage(page.texture, rect, field.texels);

    constexpr float texel = 1.f / float(kPageSide);
    letter.picture = {field.left, field.top, field.right, field.bottom, float(rect.x1) * texel, float(rect.y1) * texel,
        float(rect.x2) * texel, float(rect.y2) * texel, drawn.wish.face->Advance(drawn.wish.character),
        u32(m_pages.size() - 1)};
    letter.state = FontFace::State::Drawn;
}
