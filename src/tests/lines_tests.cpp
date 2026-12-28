// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The texts of the interface (xrUICore/Lines) with the engine's fonts: where they break and where their letters stand on
// screens of different sizes. Up to 1440 lines a font is the picture of its letters, above that their outlines.
#include "ui_screen.h"

#include "xrEngine/GameFont.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/Static/UIStaticItem.h"

#include <format>

namespace
{
using tests::Screen;

// The texts of the string tables the engine ships, in both languages.
xr_vector<xr_string> shipped_texts()
{
    constexpr std::string_view begin = "<text>", end = "</text>";
    xr_vector<xr_string> texts;
    for (const char* language : {"eng", "rus"})
        for (const auto& entry : std::filesystem::directory_iterator(tests::shipped_gamedata() / "configs/text" / language))
        {
            const std::string table = tests::bytes_of(entry.path());
            for (size_t from = 0; (from = table.find(begin, from)) != table.npos;)
            {
                from += begin.size();
                const size_t to = table.find(end, from);
                if (to == table.npos)
                    break;
                xr_string text(table.data() + from, to - from);
                std::replace_if(text.begin(), text.end(), [](char c) { return u8(c) < ' '; }, ' ');
                if (!text.empty())
                    texts.push_back(std::move(text));
            }
        }
    return texts;
}
} // namespace

TEST(ui, a_text_breaks_alike_on_every_screen)
{
    const xr_vector<xr_string> texts = shipped_texts();
    CHECK(texts.size() > 1000, "%zu texts", texts.size());

    struct Laid
    {
        xr_vector<xr_string> lines;
        float width; // of the text as one line, in heights of the screen
    };
    xr_vector<Laid> first;
    for (const u32 screen_lines : {1080u, 720u, 1440u, 2160u})
    {
        const Screen screen(screen_lines);
        const bool reference = first.empty();
        size_t at = 0;
        u32 different = 0, wide = 0;
        xr_string example;
        for (CGameFont* font : {UI().Font().pFontLetterica16Russian, UI().Font().Find("letterica18", 14.22f)})
        {
            CUILines lines;
            lines.SetFont(font);
            lines.SetTextComplexMode();
            CTextRun run;
            for (const xr_string& text : texts)
            {
                font->Layout(run, text);
                const float half = run.Width() * 0.5f;
                const u32 fits = font->CutToWidth(half, text);
                if (std::fabs(run.Width() - font->SizeOf_(text.c_str())) > 0.01f || fits > text.size() ||
                    font->SizeOf_(xr_string(text, 0, fits).c_str()) > half)
                    ++wide;

                lines.SetText(text.c_str());
                for (const float width : {90.f, 140.f, 200.f, 287.f, 320.f, 450.5f})
                {
                    lines.m_wndSize.set(width, 0.f);
                    lines.ParseText(true);
                    Laid laid{{}, run.Width() / float(screen_lines)};
                    for (const CUILine& line : lines.Lines())
                        laid.lines.push_back(line.Text());
                    if (reference)
                        first.push_back(std::move(laid));
                    else if (const Laid& before = first[at++];
                        laid.lines != before.lines || std::fabs(laid.width - before.width) > 1e-4f * before.width)
                    {
                        ++different;
                        example = text;
                    }
                }
            }
        }
        CHECK(!different, "%u of %zu texts break otherwise at %u lines: %s", different, first.size(), screen_lines, example.c_str());
        CHECK(!wide, "%u texts are measured otherwise than they are laid out at %u lines", wide, screen_lines);
    }
}

TEST(ui, a_line_that_is_not_on_the_left_keeps_no_space_at_its_end)
{
    const Screen screen(1440);
    CUILines lines;
    lines.SetFont(UI().Font().pFontLetterica18Russian);
    lines.SetTextComplexMode();
    lines.m_wndSize.set(120.f, 0.f);
    lines.SetText("A detector finds what the eye does not see");
    for (const auto align : {CGameFont::alLeft, CGameFont::alCenter, CGameFont::alRight})
    {
        lines.SetTextAlignment(align);
        lines.ParseText();
        CHECK(lines.Lines().size() > 1);
        for (size_t line = 0; line + 1 < lines.Lines().size(); ++line)
            CHECK(lines.Lines()[line].Text().ends_with(' ') == (align == CGameFont::alLeft));
        CHECK(lines.Lines().back().Text().ends_with("see"));
    }
}

TEST(ui, a_word_stands_in_the_same_place_on_every_screen)
{
    constexpr size_t letters = 7;
    xr_vector<Fvector2> first; // the middles of the letters, in units of the interface
    for (const u32 screen_lines : {1080u, 720u, 2160u})
    {
        Screen screen(screen_lines);
        CUILines lines;
        lines.SetFont(UI().Font().pFontLetterica18Russian);
        lines.SetTextComplexMode();
        lines.m_wndSize.set(400.f, 30.f);
        lines.SetText("Weapons");

        // Outlines are drawn on a thread of their own: a letter is there some frames after it is first asked for.
        const tests::Stopwatch time;
        do
        {
            screen.paper.corners.clear();
            ++Device.dwFrame;
            lines.Draw(100.f, 200.f);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while (screen.paper.corners.size() < letters * 4 && time.ms() < 20'000.);
        CHECK(screen.paper.corners.size() == letters * 4, "%zu corners at %u lines", screen.paper.corners.size(), screen_lines);
        if (screen.paper.corners.size() != letters * 4)
            return;
        CHECK(screen.paper.pages.empty() == (screen_lines == 1080) && screen.paper.neat);

        const float across = float(Device.dwWidth) / UI_BASE_WIDTH, down = float(Device.dwHeight) / UI_BASE_HEIGHT;
        for (size_t letter = 0; letter < letters; ++letter)
        {
            const UIVertex& low = screen.paper.corners[letter * 4 + 1]; // left top
            const UIVertex& high = screen.paper.corners[letter * 4 + 2]; // right bottom
            CHECK(low.x < high.x && low.y < high.y);
            const Fvector2 middle{(low.x + high.x) * 0.5f / across, (low.y + high.y) * 0.5f / down};
            CHECK(middle.x > 100.f && middle.x < 200.f && middle.y > 200.f && middle.y < 200.f + 24.f);
            if (first.size() < letters)
                first.push_back(middle);
            else
                CHECK_NEAR(middle.x, first[letter].x, 1.5f, "letter %zu", letter);
        }
    }
}

// A cursor drawn from its form alone is such a shader.
TEST(ui, a_shader_without_a_texture_has_the_whole_item)
{
    Screen screen(1440);
    for (const bool bare : {false, true})
        for (const bool turned : {false, true})
        {
            tests::PaperShader::bare = bare;
            CUIStaticItem item;
            item.CreateShader("ui\\lines_16", "font");
            item.SetPos(100.f, 100.f);
            item.SetSize({64.f, 64.f});
            screen.paper.corners.clear();
            turned ? item.Render(0.f) : item.Render();
            tests::PaperShader::bare = false;

            CHECK(screen.paper.corners.size() == 4, "%zu corners", screen.paper.corners.size());
            Fvector2 low{2.f, 2.f}, high{-2.f, -2.f};
            for (const UIVertex& corner : screen.paper.corners)
            {
                low.min({corner.u, corner.v});
                high.max({corner.u, corner.v});
            }
            CHECK(low.similar({0.f, 0.f}, 0.001f) && high.similar({1.f, 1.f}, 0.001f), "%f %f .. %f %f", low.x, low.y, high.x, high.y);
        }
}
