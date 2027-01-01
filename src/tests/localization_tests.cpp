// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A language is a folder of texts with an optional language.ltx (docs/dead-air/LOCALIZATION.md): what the game makes of the
// folders of a small game with two modules, of the descriptions, right and wrong, and of the encodings.
#include "check.h"

#include "xrCore/xrCore.h"
#include "xrXms/xms_core.h"
#include "xrEngine/device.h"
#include "xrEngine/EventAPI.h"
#include "xrEngine/IInputReceiver.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrLocalization/Languages.h"
#include "xrLocalization/StringTable.h"
#include "xrLocalization/TextSigns.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace
{
using Strings = std::initializer_list<std::pair<const char*, const char*>>;

std::vector<std::string> g_said;

void put(const std::filesystem::path& path, const std::string& bytes)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << bytes;
}

void put_texts(const std::filesystem::path& path, const char* encoding, const Strings strings)
{
    std::string xml = std::format("<?xml version=\"1.0\" encoding=\"{}\"?>\n<string_table>\n", encoding);
    for (const auto& [id, text] : strings)
        xml += std::format("<string id=\"{}\"><text>{}</text></string>\n", id, text);
    put(path, xml + "</string_table>\n");
}

// A game in Russian and English with folders of other languages, and two modules that give one name.
void make_game()
{
    [[maybe_unused]] static const bool once = [] {
        const std::filesystem::path game = tests::scratch_path(), texts = game / "gamedata/configs/text";

        put_texts(texts / "rus/grizzly.xml", "windows-1251", {{"st_yes", "of the engine"}, {"st_engine", "of the engine"}});
        put_texts(texts / "rus/a_game.xml", "windows-1251",
            {{"st_yes", "\xC4\xE0"}, {"st_cat", "\xCA\xEE\xF2"}, {"st_last", "a"}, {"st_key_mouse1", "\xCB\xCA\xCC"}});
        put_texts(texts / "eng/a_game.xml", "utf-8", {{"st_yes", "Yes"}, {"st_word", "Word"}, {"st_jump", "Press $$ACTION_jump$$"},
            {"st_none", "$$ACTION_no_such$$"}, {"st_lacking", "a\xE4\xBD\xA0" "b"}, {"st_key_mouse1", "LMB"}});
        put_texts(texts / "eng/b_game.xml", "windows-1251", {{"st_last", "b"}, {"st_dash", "a \x97 b"}});

        // Described, in UTF-8, with half of the texts.
        put(texts / "new/language.ltx", "\xEF\xBB\xBF; Made by a test.\r\n[language]\r\n"
            "name = \xD0\x9D\xD0\xBE\xD0\xB2\xD1\x8B\xD0\xB9 ; new\r\n"
            "code = nw-QA\r\ncode_page = 1250\r\nbase = eng\r\nkeyboard = 12 \xC5\x82; ab\r\n");
        put_texts(texts / "new/texts.xml", "utf-8", {{"st_yes", "\xC5\xBB\xC3\xB3\xC5\x82\xC4\x87"}});
        put(texts / "all/language.ltx", "[language]\nname = \xE4\xBD\xA0\ncode = al\ncode_page = utf-8\n");
        put_texts(texts / "all/texts.xml", "utf-8", {{"st_yes", "\xE4\xBD\xA0"}});
        put(texts / "bad/language.ltx", "[language]\nname = Bad\nwithout a value\ncolour = red\ncode = b d\n"
            "code_page = 866\nbase = nowhere\nkeyboard = 1234567890123\n");
        put_texts(texts / "bad/texts.xml", "windows-1251", {{"st_yes", "\xC4\xE0"}});

        // Without a description: one the game knows, one that only its files tell of.
        put_texts(texts / "pol/a.xml", "windows-1250", {{"st_yes", "\xA3"}});
        put_texts(texts / "pol/b.xml", "windows-1251", {{"st_word", "\xB3"}});
        put_texts(texts / "old/texts.xml", "windows-1252", {{"st_yes", "caf\xE9"}});

        // No languages.
        put_texts(texts / "ger/grizzly.xml", "windows-1252", {{"st_yes", "ja"}});
        put_texts(texts / "map_desc/texts.xml", "windows-1251", {{"st_yes", "map"}});

        const std::filesystem::path modules = game / "modules";
        put(modules / "order.ltx", "qa.first\nqa.second\n");
        for (const std::string name : {"first", "second"})
            put(modules / name / "mod.ltx", std::format("[module]\nid = qa.{}\nname = {}\nversion = 1\nmode = *\n", name, name));
        // The later module counts, whatever the files are called.
        put_texts(modules / "first/gamedata/configs/text/rus/z_first.xml", "windows-1251",
            {{"st_shared", "first"}, {"st_last", "module"}});
        put_texts(modules / "second/gamedata/configs/text/rus/b_second.xml", "utf-8", {{"st_shared", "\xD0\x94\xD0\xB0"}});

        tests::start_file_system();
        return true;
    }();
}

// The game started with this localization.ltx.
void start_in(const std::string& language, const std::string& font_prefix = {})
{
    make_game();
    tests::set_settings(std::format("[string_table]\n        font_prefix = {}\n        language = {}\n", font_prefix, language));
    g_said.clear();
    const LogCallback before = SetLogCB({[](void*, pcstr line) { g_said.emplace_back(line); }, nullptr});
    CStringTable::Destroy();
    CStringTable::Choose(nullptr);
    StringTable().Init();
    SetLogCB(before);
}

std::string text(const char* id) { return StringTable().translate(id).c_str(); }

bool said(const std::string& words)
{
    return std::ranges::any_of(g_said, [&](const std::string& line) { return line.contains(words); });
}

const Localization::Language& found(const std::string_view folder)
{
    static const Localization::Language none{};
    const auto& all = Localization::languages();
    const auto it = std::ranges::find_if(all, [folder](const Localization::Language& one) { return one.folder == folder; });
    CHECK(it != all.end(), "%s", folder.data());
    return it != all.end() ? *it : none;
}
} // namespace

TEST(localization, a_folder_and_a_description_make_a_language)
{
    start_in("new");
    const Localization::Language& now = Localization::current();
    CHECK(now.folder == "new" && now.code == "nw-QA" && now.page == CodePage::CentralEuropean && now.font_prefix == "_cent");
    CHECK(now.name == "\xD0\x9D\xD0\xBE\xD0\xB2\xD1\x8B\xD0\xB9");
    // A key of the keyboard may be the sign that begins a comment elsewhere.
    CHECK(now.keyboard.keys[0][1] == U'2' && now.keyboard.keys[1][0] == 0x0142 && now.keyboard.keys[1][1] == U';');
    CHECK(now.keyboard.keys[2][1] == U'b');
    CHECK(TextPage() == CodePage::CentralEuropean && StringTable().GetCurrentFontPrefix() == "_cent");

    CHECK(text("st_yes") == "\xAF\xF3\xB3\xE6", "its own, in its page");
    CHECK(text("st_word") == "Word" && text("st_dash") == "a \x97 b", "that of its base");
    CHECK(text("st_cat") == "st_cat", "a text without letters in its page stands in for nothing");
    CHECK(text("st_last") == "b", "the base before the others");
    // Its letters are not in the page of the texts.
    CHECK(Localization::title(now) == "new");
    CHECK(Localization::title(found("bad")) == "Bad");
}

TEST(localization, the_cache_holds_the_texts_of_all_the_languages)
{
    start_in("new");
    start_in("new");
    CHECK(said("loaded cache"));
    CHECK(text("st_yes") == "\xAF\xF3\xB3\xE6" && text("st_word") == "Word" && text("st_cat") == "st_cat");
}

TEST(localization, a_language_in_utf8)
{
    start_in("all");
    CHECK(TextPage() == CodePage::Utf8);
    CHECK(text("st_yes") == "\xE4\xBD\xA0");
    CHECK(text("st_cat") == "\xD0\x9A\xD0\xBE\xD1\x82" && text("st_dash") == "a \xE2\x80\x94 b");
    CHECK(Localization::title(Localization::current()) == "\xE4\xBD\xA0");
}

TEST(localization, a_wrong_description_is_said_and_survived)
{
    start_in("bad");
    const Localization::Language& now = Localization::current();
    CHECK(now.described && now.name == "Bad" && now.code == "en" && now.page == CodePage::Cyrillic);
    CHECK(now.keyboard == Localization::Keyboard{});
    CHECK(text("st_yes") == "\xC4\xE0" && text("st_word") == "Word");
    for (const char* words : {"without a value", "'colour'", "code: ", "code_page: ", "'nowhere'", "keyboard: "})
        CHECK(said(words), "%s", words);
}

TEST(localization, a_folder_without_a_description)
{
    start_in("pol");
    CHECK(Localization::current().code == "pl" && Localization::current().page == CodePage::CentralEuropean);
    CHECK(text("st_yes") == "\xA3");
    CHECK(text("st_word") == "\xB3", "its first line is that of a file in another language");
    CHECK(said("b.xml"));

    start_in("old");
    CHECK(TextPage() == CodePage::Western && text("st_yes") == "caf\xE9" && text("st_word") == "Word");
}

// What localization.ltx says of the language it names counts more than what is known of the folder.
TEST(localization, the_prefix_of_the_fonts_in_localization_ltx)
{
    start_in("old");
    CHECK(StringTable().GetCurrentFontPrefix() == "" && TextPage() == CodePage::Western);
    start_in("old", "_cent");
    CHECK(StringTable().GetCurrentFontPrefix() == "_cent" && TextPage() == CodePage::CentralEuropean);
    start_in("rus");
    CHECK(StringTable().GetCurrentFontPrefix() == "" && TextPage() == CodePage::Cyrillic);
    start_in("new", "_west");
    CHECK(StringTable().GetCurrentFontPrefix() == "_west" && TextPage() == CodePage::Western);
}

TEST(localization, the_engine_the_game_and_the_modules_in_their_order)
{
    start_in("rus");
    CHECK(text("st_engine") == "of the engine" && text("st_yes") == "\xC4\xE0");
    CHECK(text("st_last") == "module" && text("st_shared") == "\xC4\xE0");
    CHECK(text("st_lacking") == "st_lacking", "a sign the page lacks is in a text of another language");
    CHECK(std::ranges::any_of(XMS::Conflicts(), [](const XMS::ConflictRow& row) { return row.subject == "string st_shared"; }));
}

TEST(localization, a_character_the_page_lacks_is_said)
{
    start_in("eng");
    CHECK(text("st_lacking") == "a?b");
    CHECK(said("[st_lacking]") && said("U+4F60"));
}

TEST(localization, the_marks_of_keys)
{
    start_in("new");
    CHECK(text("st_jump") == std::string("Press ") + ActionMark(kJUMP).data());
    CHECK(text("st_none") == "$$ACTION_no_such$$");
}

TEST(localization, the_language_changes_without_a_restart)
{
    start_in("rus");
    const u32 revision = CStringTable::Revision();
    StringTable().ReloadLanguage();
    CHECK(CStringTable::Revision() == revision, "the same language");
    CStringTable::Choose("new");
    StringTable().ReloadLanguage();
    CHECK(CStringTable::Revision() == revision + 1);
    CHECK(Localization::current().folder == "new" && StringTable().GetCurrentLanguage() == "new");
    CHECK(StringTable().GetCurrentFontPrefix() == "_cent" && text("st_yes") == "\xAF\xF3\xB3\xE6");
}

TEST(localization, a_key_goes_by_its_name_in_the_language_in_use)
{
    start_in("eng");
    CInput input;
    pInput = &input;
    Console = xr_new<CConsole>();
    CCC_RegisterInput();
    Console->Execute("bind jump mouse1");
    CHECK(std::string(GetActionBinding(kJUMP)) == "LMB");
    CStringTable::Choose("rus");
    StringTable().ReloadLanguage();
    CHECK(std::string(GetActionBinding(kJUMP)) == "\xCB\xCA\xCC");
    pInput = nullptr;
}

// Mods change the language in localization.ltx: a choice the player made before that counts no longer.
TEST(localization, a_choice_counts_while_localization_ltx_says_the_same)
{
    start_in("rus");
    CStringTable::Choose("eng");
    CStringTable::ChosenBeside("rus");
    StringTable().ReloadLanguage();
    CHECK(Localization::current().folder == "eng" && std::string(CStringTable::LanguageInLtx()) == "rus");
    CStringTable::ChosenBeside("fra");
    StringTable().ReloadLanguage();
    CHECK(Localization::current().folder == "rus");
}

TEST(localization, the_languages_of_the_game)
{
    start_in("rus");
    std::string folders, offered;
    for (const Localization::Language& one : Localization::languages())
    {
        folders += one.folder + " ";
        offered += one.offered ? one.folder + " " : "";
    }
    CHECK(folders == "all bad eng new old pol rus ", "%s", folders.c_str());
    // A file out of four is a few texts of a mod.
    CHECK(offered == "all bad eng new pol rus ", "%s", offered.c_str());

    const xr_vector<xr_string> order = Localization::order("new");
    CHECK(order[0] == "new" && order[1] == "eng" && order[2] == "rus" && std::ranges::contains(order, xr_string("pol")));
    CHECK(Localization::order().front() == "rus" && Localization::order()[1] == "eng");
    CHECK(Localization::language("fra").page == CodePage::Western && Localization::language("nobody").base == "eng");
}

TEST(localization, the_texts_a_language_lacks)
{
    start_in("new");
    g_said.clear();
    const LogCallback before = SetLogCB({[](void*, pcstr line) { g_said.emplace_back(line); }, nullptr});
    Localization::tell_missing();
    SetLogCB(before);
    CHECK(said("a_game.xml] 5") && said("st_jump st_key_mouse1 st_lacking st_none st_word"), "of the base");
    CHECK(said("st_cat") && !said("st_yes"));
}
