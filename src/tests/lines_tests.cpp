// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The texts of the interface (xrUICore/Lines) with the engine's fonts: where they break and where their letters stand on
// screens of different sizes. Up to 1440 lines a font is the picture of its letters, above that their outlines.
#include "ui_paper.h"

#include "xrEngine/GameFont.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/Lines/UILines.h"
#include "xrUICore/Static/UIStaticItem.h"

#include <format>

namespace
{
const std::filesystem::path& shipped_gamedata()
{
    static const std::filesystem::path folder =
        std::filesystem::path(GRIZZLY_TESTS_FOLDER) / "../../packaging/dead-air-x64/compatibility/gamedata";
    return folder;
}

std::string bytes_of(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// The texts of the string tables the engine ships, in both languages.
xr_vector<xr_string> shipped_texts()
{
    constexpr std::string_view begin = "<text>", end = "</text>";
    xr_vector<xr_string> texts;
    for (const char* language : {"eng", "rus"})
        for (const auto& entry : std::filesystem::directory_iterator(shipped_gamedata() / "configs/text" / language))
        {
            const std::string table = bytes_of(entry.path());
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

// The interface on a screen of so many lines. Its fonts are the two the engine ships the widths of; what their picture
// is does not matter here, so it is any file with the checksum the outlines ask for.
class Screen
{
    tests::Configs m_configs;
    std::string m_text;
    std::unique_ptr<IReader> m_reader;
    std::unique_ptr<CInifile> m_settings;

    const CInifile* m_settings_before = pSettings;
    const u32 m_width_before = Device.dwWidth, m_height_before = Device.dwHeight;
    const bool m_active_before = Device.b_is_Active;

    static void LayFonts(const tests::Configs& configs)
    {
        if (!FS.path_exist("$game_textures$"))
        {
            string_path data;
            FS.update_path(data, "$game_data$", "");
            FS.append_path("$game_textures$", data, "textures\\", true);
        }
        constexpr std::string_view picture = "the picture of a font";
        const u32 checksum = crc32(picture.data(), u32(picture.size()));
        const std::filesystem::path& shipped = shipped_gamedata();
        for (const char* size : {"16", "18"})
        {
            const std::string name = std::format("lines_{}", size);
            const std::string widths = std::format("textures/ui/ui_font_letter_{}_1600_west.ini", size);
            tests::lay_game_file("textures\\ui\\", name + ".ini", bytes_of(shipped / widths));
            tests::lay_game_file("textures\\ui\\", name + ".dds", picture);
        }
        tests::lay_game_file("fonts\\", "arial.ttf", bytes_of(shipped / "fonts/arial.ttf"));
        configs.Lay("", "dead_air_x64_fonts.ltx",
            std::format("[font_faces]\r\nlines_16 = arial, 19.15, 16.03, {0:08x}\r\nlines_18 = arial, 24.69, 19.16, {0:08x}\r\n",
                checksum));
        configs.Lay("ui\\", "color_defs.xml", "<colors>\r\n<color name=\"white\" r=\"255\" g=\"255\" b=\"255\"/>\r\n</colors>\r\n");
    }

public:
    tests::Paper paper;

    explicit Screen(u32 lines)
    {
        LayFonts(m_configs);
        for (const char* section : {"hud_font_medium", "hud_font_di", "ui_font_arial_14", "ui_font_graffiti19_russian",
                 "ui_font_graffiti22_russian", "ui_font_letterica16_russian", "ui_font_letterica18_russian", "ui_font_graff_32",
                 "ui_font_graff_50", "ui_font_letter_25", "stat_font"})
            m_text += std::format("[{}]\r\nshader = font\r\ntexture = ui\\lines_{}\r\n", section,
                std::string_view(section).starts_with("ui_font_letterica18") ? "18" : "16");
        m_reader = std::make_unique<IReader>(m_text.data(), m_text.size());
        m_settings = std::make_unique<CInifile>(m_reader.get());
        pSettings = m_settings.get();
        Device.dwWidth = lines * 16 / 9;
        Device.dwHeight = lines;
        Device.b_is_Active = true;
        GEnv.UI = xr_new<UICore>();
    }
    ~Screen()
    {
        xr_delete(GEnv.UI);
        Device.b_is_Active = m_active_before;
        Device.dwWidth = m_width_before;
        Device.dwHeight = m_height_before;
        pSettings = m_settings_before;
    }
};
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
    for (const u32 screen_lines : {1440u, 2160u, 2880u})
    {
        const Screen screen(screen_lines);
        const bool reference = first.empty();
        size_t at = 0;
        u32 different = 0, wide = 0;
        xr_string example;
        for (CGameFont* font : {UI().Font().pFontLetterica16Russian, UI().Font().pFontLetterica18Russian})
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
    for (const u32 screen_lines : {1440u, 2160u})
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
        CHECK(screen.paper.pages.empty() == (screen_lines <= 1440) && screen.paper.neat);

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
