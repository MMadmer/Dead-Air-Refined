// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The theme the game ships: every palette is read, turns the colours that follow its seeds and leaves what has a meaning, and
// text can be read on each; the player's own seeds lie over a palette.
#include "ui_paper.h"

#include "xrUICore/Static/UIShape.h"
#include "xrUICore/ui_base.h"

namespace
{
std::string shipped(pcstr name)
{
    std::ifstream file(std::filesystem::path(GRIZZLY_TESTS_FOLDER) /
        "../../packaging/dead-air-x64/compatibility/gamedata/configs/ui" / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// For as long as it stands the theme is the shipped one, and then nobody's.
struct Theme
{
    tests::Configs configs;
    Theme()
    {
        for (const pcstr name : {"ui_theme.xml", "ui_themes.xml", "ui_looks.xml"})
            configs.Lay("ui\\", name, shipped(name));
        UITheme::Reset();
    }
    ~Theme()
    {
        UITheme::ChoosePalette("");
        UITheme::Reset();
    }
};

u32 colour(pcstr name)
{
    u32 value = 0;
    CHECK(UITheme::Color(name, value), "%s", name);
    return value;
}

// WCAG 2.1: the share of light, and how far two of them are apart.
float light(u32 value)
{
    const auto part = [](u32 c)
    {
        const float s = float(c) / 255.f;
        return s <= 0.04045f ? s / 12.92f : powf((s + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * part(color_get_R(value)) + 0.7152f * part(color_get_G(value)) + 0.0722f * part(color_get_B(value));
}

float contrast(u32 a, u32 b)
{
    const float one = light(a), other = light(b);
    return (std::max(one, other) + 0.05f) / (std::min(one, other) + 0.05f);
}
} // namespace

TEST(interface_theme, every_palette_can_be_read_and_differs)
{
    const Theme theme;
    const auto& palettes = UITheme::Palettes();
    CHECK(palettes.size() >= 4 && !xr_strcmp(palettes.front().name, "ash"));

    std::map<u32, shared_str> accents;
    const u32 good = colour("good"), bad = colour("bad");
    for (const auto& palette : palettes)
    {
        UITheme::ChoosePalette(palette.name.c_str());
        CHECK(!xr_strcmp(UITheme::Palette(), palette.name));
        CHECK(accents.emplace(colour("accent"), palette.name).second, "%s", palette.name.c_str());
        CHECK(colour("good") == good && colour("bad") == bad);

        const u32 panel = colour("panel");
        CHECK(contrast(colour("text"), panel) >= 7.f, "%s", palette.name.c_str());
        CHECK(contrast(colour("text_dim"), panel) >= 4.5f, "%s", palette.name.c_str());
        CHECK(contrast(colour("text_muted"), panel) >= 3.f, "%s", palette.name.c_str());
        CHECK(contrast(colour("text_dark"), colour("accent")) >= 4.5f, "%s", palette.name.c_str());
        CHECK(contrast(colour("button_text"), colour("button_fill")) >= 4.5f, "%s", palette.name.c_str());
    }
}

TEST(interface_theme, the_players_own_seed_lies_over_a_palette)
{
    const Theme theme;
    UITheme::ChoosePalette("steel");
    const u32 steel = colour("accent");
    UITheme::SetSeed("accent", color_rgba(200, 60, 40, 255));
    CHECK(colour("accent") != steel && UITheme::SeedChosen("accent"));
    UITheme::ResetSeed("accent");
    CHECK(colour("accent") == steel && !UITheme::SeedChosen("accent"));
    UITheme::ChoosePalette("nobody_made_it");
    CHECK(colour("accent") != 0);
    // The choice waits for the module that brings it.
    CHECK(!xr_strcmp(UITheme::Palette(), "ash") && !xr_strcmp(UITheme::ChosenPalette(), "nobody_made_it"));
    UITheme::ChoosePalette("");
    CHECK(!xr_strcmp(UITheme::ChosenPalette(), "ash"));
}

TEST(interface_theme, a_look_is_of_the_theme_and_its_states_follow_it)
{
    const Theme theme;
    const SUIShapeSkin* button = UITheme::Skin("button");
    CHECK(button);
    CHECK(button->looks[SUIShapeSkin::Normal].kind == SUIShapeStyle::Kind::Slab);
    CHECK(button->looks[SUIShapeSkin::Pushed].kind == SUIShapeStyle::Kind::Pressed);
    CHECK(button->looks[SUIShapeSkin::Highlight].fill == colour("accent"));
    CHECK(UITheme::Skin("combo_list") && UITheme::Skin("hint_shade") && !UITheme::Skin("nobody_made_it"));
}
