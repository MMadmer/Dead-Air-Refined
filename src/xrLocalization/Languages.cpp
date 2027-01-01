// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Languages.h"

#include "StringTable.h"
#include "TextFiles.h"

#include "xrCore/Tuning.h"
#include "xrNet/Text.h"

#include <algorithm>
#include <array>

namespace
{
using Localization::Keyboard, Localization::Language;

// The letters of the keyboards are not ASCII, which the files of configs\engine are written in.
constexpr std::u32string_view kLatinKeys = U"1234567890-_ qwertyuiop., asdfghjkl'!? zxcvbnm()+/:";
constexpr std::u32string_view kRussianKeys = U"1234567890-_ "
    U"\u0439\u0446\u0443\u043A\u0435\u043D\u0433\u0448\u0449\u0437\u0445\u044A "
    U"\u0444\u044B\u0432\u0430\u043F\u0440\u043E\u043B\u0434\u0436\u044D\u0451 "
    U"\u044F\u0447\u0441\u043C\u0438\u0442\u044C\u0431\u044E.,!";

constexpr std::pair<std::string_view, std::u32string_view> kKeyboards[] = {{"eng", kLatinKeys}, {"rus", kRussianKeys}};

struct Known
{
    xr_string folder, code, base;
    CodePage page{CodePage::Cyrillic};
};

struct KnownLanguages
{
    xr_vector<xr_string> of_the_game, not_languages;
    xr_string native;
    u32 offered_from;
    xr_vector<Known> rows; // the folders that are known without a description

    void Read(const Tuning::Section& in)
    {
        in(of_the_game, "of_the_game");
        in(native, "native");
        in(not_languages, "not_languages");
        in(offered_from, "offered_from");
        in.beside("engine_known_languages").each<std::array<xr_string, 3>>([&](const pcstr folder, const std::array<xr_string, 3>& row)
        {
            rows.push_back({folder, row[0], row[2], Localization::page_named(row[1]).value_or(CodePage::Cyrillic)});
        });
    }

    bool Knows(const std::string_view folder) const { return std::ranges::contains(rows, folder, &Known::folder); }
};
const Tuning::Table<KnownLanguages> g_known{"engine_languages"};

// The font whose pictures tell the page of a translation.
struct TellingFont
{
    shared_str section;

    void Read(const Tuning::Section& in) { in(section, "letterica18"); }
};
const Tuning::Table<TellingFont> g_telling_font{"engine_game_fonts"};

xr_vector<Language> s_languages;
Language s_current;
xr_vector<xr_string> s_order;

// Whose font textures hold the letters of a page. Those of the Western one have the outlines with the most letters, which
// is what a language in UTF-8 is drawn with.
constexpr pcstr suffix_of(const CodePage page)
{
    switch (page)
    {
    case CodePage::CentralEuropean: return "_cent";
    case CodePage::Western:
    case CodePage::Utf8: return "_west";
    default: return "";
    }
}

std::optional<CodePage> page_of_suffix(const std::string_view suffix)
{
    if (suffix == "_cent")
        return CodePage::CentralEuropean;
    if (suffix == "_west")
        return CodePage::Western;
    return std::nullopt;
}

// Rows of keys with spaces between them; none when a row or a key is one too many.
constexpr std::optional<Keyboard> keyboard_of(const std::u32string_view rows)
{
    Keyboard made;
    int row = 0, column = 0;
    for (const char32_t c : rows)
    {
        if (c == U' ' || c == U'\t')
        {
            row += column ? 1 : 0;
            column = 0;
            continue;
        }
        if (row == Keyboard::Rows || column == Keyboard::Columns)
            return std::nullopt;
        made.keys[row][column++] = c;
    }
    return made;
}

Language known(const std::string_view folder)
{
    Language language;
    language.folder = folder;
    if (!g_known->of_the_game.empty())
        language.base = g_known->of_the_game.front();
    if (const auto it = std::ranges::find(g_known->rows, folder, &Known::folder); it != g_known->rows.end())
    {
        language.code = it->code;
        language.page = it->page;
        language.base = it->base;
    }
    for (const auto& [of, keys] : kKeyboards)
        if (of == folder)
            language.keyboard = keyboard_of(keys).value_or(Keyboard{});
    language.font_prefix = suffix_of(language.page);
    return language;
}

xr_string file_of(const std::string_view folder, const std::string_view name)
{
    return xr_string("text" DELIMITER).append(folder).append(DELIMITER).append(name);
}

// `file`: from $game_config$ on; empty: there is no such file.
xr_string contents_of(const xr_string& file)
{
    xr_string text;
    if (IReader* reader = FS.r_open("$game_config$", file.c_str()))
    {
        text.assign(static_cast<pcstr>(reader->pointer()), size_t(reader->length()));
        FS.r_close(reader);
    }
    return text;
}

// The page of a folder nobody knows and nobody has described is the one its files say they are written in.
std::optional<CodePage> page_of_files(const std::string_view folder)
{
    for (const FS_File& file : Localization::text_files(folder))
    {
        if (Localization::is_engine_file(file))
            continue;
        const xr_string text = contents_of(file_of(folder, file.name));
        const std::string_view head = std::string_view(text).substr(0, 512);
        const size_t at = head.find("encoding");
        const size_t quote = at == head.npos ? head.npos : head.find_first_of("\"'", at);
        const size_t end = quote == head.npos ? head.npos : head.find(head[quote], quote + 1);
        if (end != head.npos)
            return Localization::page_named(head.substr(quote + 1, end - quote - 1));
    }
    return std::nullopt;
}

std::u32string characters_of(const std::string_view utf8)
{
    std::u32string characters;
    for (size_t at = 0; at < utf8.size();)
        characters += NextCharacter(utf8, at, CodePage::Utf8);
    return characters;
}

// A description is written by hand: what is wrong in it is said, and the rest of it counts.
class Description
{
    Language& m_language;
    const xr_string m_file;
    bool m_prefix_given{};

    void Wrong(const xr_string& what) const { Msg("! [%s] %s", m_file.c_str(), what.c_str()); }

    void SetKeyboard(const std::string_view value)
    {
        const std::optional<Keyboard> keyboard = keyboard_of(characters_of(value));
        if (!keyboard || *keyboard == Keyboard{})
            return Wrong("keyboard: it is up to 4 rows of up to 12 characters");
        m_language.keyboard = *keyboard;
    }

    void Set(const std::string_view key, std::string_view value)
    {
        if (key == "keyboard")
            return SetKeyboard(value);
        // What follows on the line may be a comment.
        value = Net::Trim(value.substr(0, std::min(value.find(" ;"), value.find("\t;"))));
        if (value.size() > 1 && value.front() == '"' && value.back() == '"')
            value = value.substr(1, value.size() - 2);

        if (key == "name")
            m_language.name = value;
        else if (key == "code")
        {
            const auto fits = [](const char c) { return isalnum(u8(c)) || c == '-'; };
            if (value.empty() || !std::ranges::all_of(value, fits))
                return Wrong("code: a code of a language is written as en or pt-BR");
            m_language.code = value;
        }
        else if (key == "code_page")
        {
            const auto page = Localization::page_named(value);
            if (!page)
                return Wrong("code_page: it is one of 1250, 1251, 1252, utf-8");
            m_language.page = *page;
        }
        else if (key == "base")
            m_language.base = Net::Lowered(value);
        else if (key == "font_prefix")
        {
            m_language.font_prefix = value;
            m_prefix_given = true;
        }
        else if (key == "font")
            m_language.font = value;
        else
            Wrong(xr_string("there is no key '").append(key).append("'"));
    }

public:
    Description(Language& language) : m_language(language), m_file(file_of(language.folder, "language.ltx")) {}

    void Read()
    {
        xr_string whole = contents_of(m_file);
        if (whole.empty())
            return;
        m_language.described = true;
        if (!IsUtf8(whole))
        {
            Wrong("it is not a text in UTF-8");
            whole = PageToUtf8(whole, CodePage::Cyrillic);
        }

        std::string_view rest = whole;
        if (constexpr std::string_view mark = "\xEF\xBB\xBF"; rest.starts_with(mark))
            rest.remove_prefix(mark.size());
        bool found = false, inside = false;
        while (!rest.empty())
        {
            const size_t end = std::min(rest.find('\n'), rest.size());
            const std::string_view line = Net::Trim(rest.substr(0, end));
            rest.remove_prefix(std::min(end + 1, rest.size()));
            if (line.empty() || line.front() == ';' || line.starts_with("//"))
                continue;
            if (line.front() == '[')
            {
                inside = Net::SameWord(line.substr(0, line.find(']')), "[language");
                found = found || inside;
                continue;
            }
            const size_t equal = line.find('=');
            if (inside && equal != line.npos)
                Set(Net::Lowered(Net::Trim(line.substr(0, equal))), Net::Trim(line.substr(equal + 1)));
            else if (inside)
                Wrong(xr_string("a line is written as key = value: ").append(line));
        }
        if (!found)
            Wrong("there is no section [language]");
        if (!m_prefix_given)
            m_language.font_prefix = suffix_of(m_language.page);
    }

    void CheckBase() const
    {
        if (m_language.described && !m_language.base.empty() &&
            (m_language.base == m_language.folder || !std::ranges::contains(s_languages, m_language.base, &Language::folder)))
            Wrong(xr_string("base: there is no other language '").append(m_language.base).append("' in the game"));
    }
};

// A translation of the old way into a language of ideographs lies in the folder of another one, and its fonts are pictures
// of Unicode: its texts are UTF-8 then.
bool has_fonts_of_unicode(const xr_string& prefix)
{
    const pcstr section = g_telling_font->section.c_str();
    if (!pSettings->section_exist(section) || !pSettings->line_exist(section, "texture"))
        return false;
    const pcstr picture = pSettings->r_string(section, pSettings->line_exist(section, "texture1600") ? "texture1600" : "texture");
    if (!picture)
        return false;
    string_path name;
    strconcat(name, picture, prefix.c_str());
    if (const pstr extension = strext(name))
        *extension = '\0';
    xr_strcat(name, ".ini");
    IReader* letters = FS.r_open("$game_textures$", name);
    if (!letters)
        return false;
    const std::string_view text{static_cast<pcstr>(letters->pointer()), size_t(letters->length())};
    const bool unicode = text.contains("[mb_symbol_coords]");
    FS.r_close(letters);
    return unicode;
}
} // namespace

namespace Localization
{
const Language& current() { return s_current; }
const xr_vector<Language>& languages() { return s_languages; }
const xr_vector<xr_string>& order() { return s_order; }
std::string_view native() { return g_known->native; }

Language language(const std::string_view folder)
{
    const auto it = std::ranges::find(s_languages, folder, &Language::folder);
    return it != s_languages.end() ? *it : known(folder);
}

xr_vector<xr_string> order(const std::string_view folder)
{
    xr_vector<xr_string> found;
    const auto follow = [&](xr_string next)
    {
        while (!next.empty() && !std::ranges::contains(found, next))
        {
            found.push_back(next);
            next = language(next).base;
        }
    };
    follow(xr_string(folder));
    for (const xr_string& own : g_known->of_the_game)
        follow(own);
    for (const Language& other : s_languages)
        follow(other.folder);
    return found;
}

xr_string title(const Language& one)
{
    // In a page that has not its letters a name would be question marks.
    const xr_string name = Utf8ToPage(one.name);
    if (!name.empty() && PageToUtf8(name) == one.name)
        return name;
    xr_string translated;
    return StringTable().TranslateIfId("ui_mm_localization_" + one.folder, translated) ? translated : one.folder;
}

std::optional<CodePage> page_named(const std::string_view name)
{
    const std::string lowered = Net::Lowered(Net::Trim(name));
    std::string_view page = lowered;
    for (const std::string_view system : {"windows-", "cp"})
        if (page.starts_with(system))
            page.remove_prefix(system.size());
    if (page == "1250")
        return CodePage::CentralEuropean;
    if (page == "1251")
        return CodePage::Cyrillic;
    if (page == "1252")
        return CodePage::Western;
    if (page == "utf-8" || page == "utf8")
        return CodePage::Utf8;
    return std::nullopt;
}

void find_languages()
{
    s_languages.clear();
    xr_vector<pstr>* folders = FS.file_list_open("$game_config$", "text" DELIMITER, FS_ListFolders | FS_RootOnly);
    if (!folders)
    {
        Msg("! Localization: there is no folder of texts");
        return;
    }
    xr_vector<size_t> sizes;
    for (const pcstr entry : *folders)
    {
        const std::string_view folder = std::string_view(entry).substr(0, xr_strlen(entry) - 1); // it ends with a separator
        // One with nothing but the engine's own strings was made by the game.
        const FS_FileSet files = text_files(folder);
        if (std::ranges::contains(g_known->not_languages, folder) || std::ranges::all_of(files, is_engine_file))
            continue;

        Language& found = s_languages.emplace_back(known(folder));
        if (!g_known->Knows(folder))
        {
            found.page = page_of_files(folder).value_or(found.page);
            found.font_prefix = suffix_of(found.page);
        }
        Description(found).Read();
        sizes.push_back(files.size());
    }
    FS.file_list_close(folders);
    for (size_t i = 0; i < sizes.size(); ++i)
        s_languages[i].offered = s_languages[i].described || sizes[i] * g_known->offered_from >= std::ranges::max(sizes);
    for (Language& found : s_languages)
        Description(found).CheckBase();
}

void choose(const std::string_view folder, const std::optional<std::string_view> font_prefix)
{
    s_current = language(folder);
    if (font_prefix && !font_prefix->empty())
    {
        s_current.font_prefix = *font_prefix;
        if (const auto page = page_of_suffix(*font_prefix); page && s_current.page != CodePage::Utf8)
            s_current.page = *page;
    }
    // Who made such a file for a folder without a description has put his letters into the textures without a suffix.
    else if (font_prefix && !s_current.described)
        s_current.font_prefix.clear();
    if (has_fonts_of_unicode(s_current.font_prefix))
        s_current.page = CodePage::Utf8;
    SetTextPage(s_current.page);
    s_order = order(folder);
}
} // namespace Localization
