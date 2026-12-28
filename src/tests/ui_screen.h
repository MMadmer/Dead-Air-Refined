// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The interface on a screen that is not there: its fonts, its configs, a renderer of paper.
#pragma once

#include "ui_paper.h"

#include "xrEngine/xr_input.h"
#include "xrUICore/Buttons/UIBtnHint.h"
#include "xrUICore/FontManager/FontManager.h"
#include "xrUICore/Static/UIShape.h"
#include "xrUICore/XML/UITextureMaster.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/ui_base.h"

#include <format>

namespace tests
{
inline const std::filesystem::path& shipped_gamedata()
{
    static const std::filesystem::path folder =
        std::filesystem::path(GRIZZLY_TESTS_FOLDER) / "../../packaging/dead-air-x64/compatibility/gamedata";
    return folder;
}

inline std::string bytes_of(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// The interface on a screen of so many lines. Its fonts are the two the engine ships the widths of; what their picture
// is does not matter here, so it is any file with the checksum the outlines ask for.
class Screen
{
    Configs m_configs;
    std::string m_text;
    std::unique_ptr<IReader> m_reader;
    std::unique_ptr<CInifile> m_settings;
    CInput m_input;

    CInput* const m_input_before = pInput;
    const CInifile* m_settings_before = pSettings;
    const u32 m_width_before = Device.dwWidth, m_height_before = Device.dwHeight;
    const bool m_active_before = Device.b_is_Active;

    static void LayFonts(const Configs& configs)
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
            lay_game_file("textures\\ui\\", name + ".ini", bytes_of(shipped / widths));
            lay_game_file("textures\\ui\\", name + ".dds", picture);
        }
        lay_game_file("fonts\\", "arial.ttf", bytes_of(shipped / "fonts/arial.ttf"));
        configs.Lay("", "dead_air_x64_fonts.ltx",
            std::format("[font_faces]\r\nlines_16 = arial, 19.15, 16.03, {0:08x}\r\nlines_18 = arial, 24.69, 19.16, {0:08x}\r\n",
                checksum));
        configs.Lay("ui\\", "color_defs.xml", "<colors>\r\n<color name=\"white\" r=\"255\" g=\"255\" b=\"255\"/>\r\n</colors>\r\n");
    }

public:
    Paper paper;

    // The interface files the engine ships, for the windows made of them.
    void LayShipped() const
    {
        for (const char* folder : {"ui", "ui/textures_descr", "text/rus", "text/eng"})
        {
            std::string within = std::string(folder) + "\\";
            std::ranges::replace(within, '/', '\\');
            for (const auto& entry : std::filesystem::directory_iterator(shipped_gamedata() / "configs" / folder))
                if (entry.is_regular_file())
                    m_configs.Lay(within.c_str(), entry.path().filename().string(), bytes_of(entry.path()));
        }
        // The bar every list falls back to is the game's own.
        m_configs.Lay("ui\\", "scroll_bar.xml", R"(<scroll_bar>
<default height="15" height_v="15">
<up_arrow width="15" height="16"><texture_e>bar</texture_e></up_arrow>
<down_arrow width="15" height="16"><texture_e>bar</texture_e></down_arrow>
<back_v width="15" height="15"><texture>bar</texture></back_v>
<box_v frame_mode="0" vertical="1"><texture>bar</texture></box_v>
</default>
</scroll_bar>)");
        // So are the pieces of the frames that are asked for by name.
        std::string pieces = "<w><file name=\"ui\\lines_16\">";
        for (const char* piece : {"back", "l", "r", "t", "b", "lt", "rt", "lb", "rb", "e"})
            for (const char* frame : {"ui_icons_PDA_tooltips", "ui_listline"})
                pieces += std::format("<texture id=\"{}_{}\" x=\"0\" y=\"0\" width=\"8\" height=\"8\"/>", frame, piece);
        m_configs.Lay("ui\\textures_descr\\", "ui_frames.xml", pieces + "</file></w>");
        UI().OnUIReset();
        g_btnHint = xr_new<CUIButtonHint>();
        g_statHint = xr_new<CUIButtonHint>();
    }

    explicit Screen(u32 lines, bool wide = true)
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
        Device.dwWidth = wide ? lines * 16 / 9 : lines * 4 / 3;
        Device.dwHeight = lines;
        Device.b_is_Active = true;
        pInput = &m_input;
        GEnv.UI = xr_new<UICore>();
    }
    ~Screen()
    {
        xr_delete(g_btnHint);
        xr_delete(g_statHint);
        xr_delete(GEnv.UI);
        pInput = m_input_before;
        Device.b_is_Active = m_active_before;
        Device.dwWidth = m_width_before;
        Device.dwHeight = m_height_before;
        pSettings = m_settings_before;
    }
};
} // namespace tests
