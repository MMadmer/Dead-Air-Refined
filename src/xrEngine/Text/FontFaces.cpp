// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "FontFaces.h"

#include "xrCore/Threading/TaskManager.hpp"
#include "Include/xrRender/UIRender.h"

#include <atomic>
#include <mutex>

namespace
{
constexpr pcstr kPages = "$user$ui_text";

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

// Draws letters in the background, one after the other: a letter takes a millisecond, and no frame waits for one.
class LetterBaker
{
    std::mutex m_lock;
    xr_vector<LetterWish> m_waiting; // the last is the next
    xr_vector<DrawnLetter> m_drawn;
    TaskHandle m_job; // the last that was begun, and whether it still looks for letters
    bool m_drawing{};
    std::atomic<bool> m_any_drawn{};

    bool DrawNext(std::unique_lock<std::mutex>& lock)
    {
        if (m_waiting.empty())
            return false;
        DrawnLetter drawn{m_waiting.back(), {}};
        m_waiting.pop_back();
        lock.unlock();

        const TrueTypeFont& font = drawn.wish.face->m_font;
        GlyphOutline outline;
        font.Outline(font.GlyphOf(drawn.wish.character), outline);
        drawn.field = DrawGlyphField(outline);

        lock.lock();
        m_drawn.push_back(std::move(drawn));
        m_any_drawn.store(true, std::memory_order_relaxed);
        return true;
    }

    void Run()
    {
        std::unique_lock lock(m_lock);
        while (DrawNext(lock))
            ;
        m_drawing = false;
    }

public:
    LetterBaker() = default;
    ~LetterBaker()
    {
        {
            std::lock_guard lock(m_lock);
            m_waiting.clear();
        }
        TaskScheduler->Wait(m_job);
    }

    // `missed`: those of them, or of the ones asked for before, that go first.
    void Ask(const xr_vector<LetterWish>& wanted, const xr_vector<LetterWish>& missed)
    {
        std::lock_guard lock(m_lock);
        m_waiting.insert(m_waiting.begin(), wanted.rbegin(), wanted.rend());
        for (auto wish = missed.rbegin(); wish != missed.rend(); ++wish)
            if (const auto it = std::find(m_waiting.begin(), m_waiting.end(), *wish); it != m_waiting.end())
                std::rotate(it, it + 1, m_waiting.end());
        if (!m_waiting.empty() && !std::exchange(m_drawing, true))
            m_job = TaskScheduler->AddServiceJob(JobPriority::High, "letters", [this] { Run(); });
    }

    // Draws the next letter on the calling thread; with none left, waits for the one the job is at.
    void Help()
    {
        std::unique_lock lock(m_lock);
        if (DrawNext(lock))
            return;
        lock.unlock();
        TaskScheduler->Wait(m_job);
    }

    void Take(xr_vector<DrawnLetter>& drawn)
    {
        if (!m_any_drawn.load(std::memory_order_relaxed))
            return;
        std::lock_guard lock(m_lock);
        std::move(m_drawn.begin(), m_drawn.end(), std::back_inserter(drawn));
        m_drawn.clear();
        m_any_drawn.store(false, std::memory_order_relaxed);
    }
};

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
    m_common = ini.read_if_exists<pcstr>("any_letter", "face", "");
    if (!ini.section_exist("font_faces"))
        return;
    for (const CInifile::Item& item : ini.r_section("font_faces").Data)
    {
        string64 face;
        float size = 0.f, baseline = 0.f;
        u32 checksum = 0;
        if (item.second.size() < sizeof(face) &&
            scan(item.second.c_str(), until(",", face), ',', size, ',', baseline, ',', hex(checksum)) == 4 && size > 0.f)
            m_traced[item.first.c_str()] = {face, size, baseline, checksum};
        else
            Msg("! [fonts] %s: [font_faces] %s is not a face, its size, its baseline and a checksum", fn, item.first.c_str());
    }
}

FontFaces::~FontFaces() = default;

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
    // While fonts are loaded, not in the frame of the first letter.
    if (!m_baker)
    {
        if (GEnv.UIRender->MakePages(kPages, PageSide, PagesAtFirst))
            m_layers = PagesAtFirst;
        m_shader->create("xms_ui_text", kPages);
        m_baker = std::make_unique<LetterBaker>();
    }
    it->second = std::move(face);
    return it->second.get();
}

const FontFaces::Traced* FontFaces::TracedOf(pcstr texture) const
{
    pcstr name = texture;
    for (pcstr c = texture; *c; ++c)
        if (*c == '\\' || *c == '/')
            name = c + 1;
    const auto it = m_traced.find(name);
    return it == m_traced.end() ? nullptr : &it->second;
}

float FontFaces::EmOfAtlas(pcstr texture) const
{
    const Traced* const traced = TracedOf(texture);
    return traced ? traced->size : 0.f;
}

SizedFace FontFaces::OfAtlas(pcstr texture)
{
    const Traced* const traced = TracedOf(texture);
    if (!traced)
        return {};

    string_path picture;
    if (!FS.exist_newest(picture, "$game_textures$", texture, {".dds", ".ktx2"}))
        return {};
    const xr_vector<u8> bytes = file_of_font(picture);
    if (crc32(bytes.data(), u32(bytes.size())) != traced->checksum)
        return {};
    return {Open(traced->face.c_str()), traced->size, traced->baseline};
}

SizedFace FontFaces::OfAnyAtlas(pcstr texture, float line)
{
    if (const Traced* const traced = TracedOf(texture))
        if (FontFace* const own = Open(traced->face.c_str()))
            return {own, traced->size, traced->baseline};
    FontFace* const common = m_common.size() ? Open(m_common.c_str()) : nullptr;
    if (!common)
        return {};
    const float size = line / std::max(common->Ascent() + common->Descent(), 0.1f);
    return {common, size, common->Ascent() * size};
}

void FontFaces::StandIn(pcstr font)
{
    m_others.clear();
    for (const pcstr name : {font, m_common.c_str()})
        if (FontFace* const face = name && name[0] ? Open(name) : nullptr)
            m_others.push_back(face);
}

FontFace* FontFaces::Other(char16_t character) const
{
    const auto it = std::ranges::find_if(m_others, [character](const FontFace* face) { return face->Has(character); });
    return it != m_others.end() ? *it : nullptr;
}

void FontFaces::Want(FontFace& face, char16_t character)
{
    FontFace::Letter& letter = face.At(character);
    if (letter.state != FontFace::State::Unknown)
        return;
    letter.state = face.Has(character) ? FontFace::State::Ahead : FontFace::State::Lacked;
    if (letter.state == FontFace::State::Ahead)
        m_wanted.push_back({&face, character});
    else if (FontFace* const other = Other(character))
        Want(*other, character);
}

void FontFaces::Miss(FontFace& face, char16_t character)
{
    Want(face, character);
    FontFace::Letter& letter = face.At(character);
    if (letter.state != FontFace::State::Ahead)
        return;
    letter.state = FontFace::State::Missed;
    ++m_missing;
    m_missed.push_back({&face, character});
}

bool FontFaces::Finish()
{
    if (!m_missing)
        return false;
    // what has no room on the pages this frame stays missing
    for (Update(m_frame); m_missing && m_drawn.empty(); Update(m_frame))
        m_baker->Help();
    return true;
}

void FontFaces::Update(u32 frame)
{
    m_frame = frame;
    if (!m_baker)
        return;

    m_baker->Take(m_drawn);
    if (!m_drawn.empty())
    {
        const auto placed = std::find_if_not(m_drawn.begin(), m_drawn.end(), [this](const DrawnLetter& l) { return Place(l); });
        m_drawn.erase(m_drawn.begin(), placed);
    }
    if (!m_wanted.empty() || !m_missed.empty())
    {
        m_baker->Ask(m_wanted, m_missed);
        m_wanted.clear();
        m_missed.clear();
    }
}

bool FontFaces::NextPage()
{
    if (m_pages.size() == m_layers && m_layers && m_layers < PagesAtMost &&
        GEnv.UIRender->MakePages(kPages, PageSide, m_layers * 2))
        m_layers *= 2;
    if (m_pages.size() < m_layers)
    {
        m_filling = u32(m_pages.size());
        m_pages.emplace_back().used = m_frame;
        return true;
    }

    // The page no text has drawn from for longest is filled anew. One of this frame is not: what is drawn from it still
    // stands in the renderer's list.
    const auto oldest = std::min_element(
        m_pages.begin(), m_pages.end(), [](const Page& a, const Page& b) { return a.used < b.used; });
    if (oldest == m_pages.end() || oldest->used == m_frame)
        return false;
    for (const LetterWish& letter : oldest->letters)
        letter.face->At(letter.character).state = FontFace::State::Unknown;
    ++s_refilled;
    m_filling = u32(oldest - m_pages.begin());
    oldest->letters.clear();
    oldest->shelf_top = oldest->shelf_height = oldest->shelf_end = 0;
    oldest->used = m_frame;
    return true;
}

bool FontFaces::MakeRoom(const GlyphField& field)
{
    if (m_filling < m_pages.size())
    {
        // Shelves of letters; a new one where the row ends.
        Page& page = m_pages[m_filling];
        const bool row_ends = page.shelf_end + field.width > PageSide;
        if (page.shelf_top + (row_ends ? page.shelf_height : 0) + field.height <= PageSide)
        {
            if (row_ends)
            {
                page.shelf_top += page.shelf_height;
                page.shelf_height = page.shelf_end = 0;
            }
            return true;
        }
    }
    return NextPage();
}

bool FontFaces::Place(const DrawnLetter& drawn)
{
    const GlyphField& field = drawn.field;
    FontFace::Letter& letter = drawn.wish.face->At(drawn.wish.character);
    const bool missed = letter.state == FontFace::State::Missed;
    if (!field.width)
    {
        m_missing -= missed;
        letter.state = FontFace::State::Empty;
        return true;
    }
    if (!MakeRoom(field))
        return false;

    Page& page = m_pages[m_filling];
    const Irect rect{{int(page.shelf_end), int(page.shelf_top)},
        {int(page.shelf_end + field.width), int(page.shelf_top + field.height)}};
    page.shelf_end += field.width;
    page.shelf_height = std::max(page.shelf_height, field.height);
    page.letters.push_back(drawn.wish);
    GEnv.UIRender->UpdatePage(kPages, m_filling, rect, field.texels);

    constexpr float texel = 1.f / float(PageSide), half = 0.5f / float(GlyphField::TexelsAnEm);
    const float first = float(m_filling);
    letter.picture = {field.left + half, field.top - half, field.right - half, field.bottom + half,
        first + (float(rect.lt.x) + 0.5f) * texel, (float(rect.lt.y) + 0.5f) * texel, first + (float(rect.rb.x) - 0.5f) * texel,
        (float(rect.rb.y) - 0.5f) * texel, drawn.wish.face->Advance(drawn.wish.character)};
    letter.page = u8(m_filling);
    m_missing -= missed;
    letter.state = FontFace::State::Drawn;
    return true;
}
