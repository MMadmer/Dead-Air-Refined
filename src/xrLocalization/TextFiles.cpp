// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "TextFiles.h"

#include "TextMarks.h"

#include "xrCore/XML/XMLDocument.hpp"
#include "xrCore/XMS/xms_core.h"

#include <algorithm>

namespace
{
using Localization::Language;

constexpr u32 kLinesOfFile = 16; // of the log, on what one file has wrong

struct Written
{
    pcstr id;
    pcstr text; // the bytes of the file
};

bool is_ascii(const std::string_view text)
{
    return std::ranges::all_of(text, [](const char c) { return u8(c) < 0x80; });
}

bool page_has(const CodePage page, const char32_t character)
{
    char byte;
    return page == CodePage::Utf8 || ByteOf(character, page, byte);
}

// What the bytes of a file are. A file of another page than its folder is believed as long as the folder's page has all its
// letters: many a translator has copied the first line from a file in another language.
CodePage page_of_file(
    const pcstr encoding, const xr_vector<Written>& strings, const Language& of, const xr_string& file, const bool tells)
{
    if (!encoding[0])
        return CodePage::Utf8;
    const std::optional<CodePage> named = Localization::page_named(encoding);
    if (named == CodePage::Utf8 || named == of.page)
        return *named;
    const auto fits = [&](const Written& string)
    {
        return std::ranges::all_of(std::string_view(string.text),
            [&](const char byte) { return page_has(of.page, CharacterOf(u8(byte), *named)); });
    };
    if (named && std::ranges::all_of(strings, fits))
        return *named;
    if (tells && !std::ranges::all_of(strings, is_ascii, &Written::text))
        Msg("! [%s] is not in %s, as it says; it is read in the code page of its language, %u", file.c_str(), encoding,
            u32(of.page));
    return of.page;
}

// Texts on their way from the page of a file to that of the game.
class Converter
{
    const xr_string& m_file;
    const CodePage m_from, m_folder, m_to;
    const bool m_tells;
    u32 m_told{};

public:
    Converter(const xr_string& file, const CodePage from, const CodePage folder, const CodePage to, const bool tells)
        : m_file(file), m_from(from), m_folder(folder), m_to(to), m_tells(tells) {}
    ~Converter()
    {
        if (m_told > kLinesOfFile)
            Msg("! [%s] ... and %u more strings with such characters", m_file.c_str(), m_told - kLinesOfFile);
    }

    // False: a letter of the text has no sign at all in the page of the game.
    bool Convert(const Written& string, xr_string& to)
    {
        const std::string_view text = string.text;
        // Bytes that are no UTF-8 in a file that says so were written in the page of the folder.
        CodePage from = m_from;
        if (from == CodePage::Utf8 && !IsUtf8(text))
            from = m_folder == CodePage::Utf8 ? CodePage::Cyrillic : m_folder;
        if (from == m_to || is_ascii(text))
        {
            to = text;
            return true;
        }

        to.clear();
        to.reserve(text.size());
        std::u32string lacking;
        bool readable = true;
        for (size_t at = 0; at < text.size();)
        {
            const char32_t character = NextCharacter(text, at, from);
            const xr_string sign = InPage(character, m_to);
            to += sign;
            if (page_has(m_to, character))
                continue;
            readable = readable && sign != "?";
            if (!lacking.contains(character))
                lacking += character;
        }
        if (m_tells && !lacking.empty() && ++m_told <= kLinesOfFile)
        {
            xr_string characters;
            for (const char32_t character : lacking)
            {
                string32 name;
                xr_sprintf(name, " U+%04X", u32(character));
                characters += name;
            }
            Msg("! [%s] string [%s]: the code page %u of the texts has no%s", m_file.c_str(), string.id ? string.id : "",
                u32(m_to), characters.c_str());
        }
        return readable;
    }
};
} // namespace

namespace Localization
{
FS_FileSet text_files(const std::string_view folder)
{
    string_path path;
    FS.update_path(path, "$game_config$", xr_string("text" DELIMITER).append(folder).append(DELIMITER).c_str());
    FS_FileSet files;
    FS.file_list(files, path, FS_ListFiles | FS_RootOnly, "*.xml");
    return files;
}

bool is_engine_file(const FS_File& file)
{
    // Under the name it has now and the one it had as OpenXRay.
    return file.name == "grizzly.xml" || file.name == "openxray.xml";
}

xr_vector<TextFile> read_texts(const Language& of, const CodePage page, const bool stands_in)
{
    const FS_FileSet found = text_files(of.folder);
    xr_vector<TextFile> files;
    files.reserve(found.size());
    for (const bool engine : {true, false})
        for (const FS_File& file : found)
            if (is_engine_file(file) == engine)
                files.emplace_back().name = file.name;

    const xr_string folder = xr_string("text" DELIMITER) + of.folder;
    // First the game, then the modules in their load order. A file the game makes for a module (its characters', its items'
    // strings) is that module's.
    if (XMS::Active())
    {
        for (TextFile& file : files)
        {
            string_path resolved;
            FS.update_path(resolved, "$game_config$", (folder + DELIMITER + file.name).c_str());
            xr_strlwr(resolved);
            if (const auto* desc = FS.GetFileDesc(resolved))
                file.layer = XMS::OwnerLayer(desc->name);
        }
        std::ranges::stable_sort(files, {}, &TextFile::layer);
    }

    // One after the other: what comes of it lies in the cache for every later start. Of a language that only stands in for
    // the one in use nothing is told: it is not the player's, and a text without its letters stands in for nothing.
    xr_vector<Written> strings;
    for (TextFile& file : files)
    {
        const xr_string name = of.folder + DELIMITER + file.name;
        XMLDocument xml;
        if (!xml.Load(CONFIG_PATH, folder.c_str(), file.name.c_str(), !stands_in))
        {
            Msg("! [%s] cannot be read: %s", name.c_str(), xml.GetErrorDesc());
            continue;
        }

        strings.clear();
        const XML_NODE root = xml.GetRoot();
        for (XML_NODE node = root ? root->FirstChild("string") : nullptr; node; node = node->NextSibling("string"))
        {
            const Written string{xml.ReadAttrib(node, "id", nullptr), xml.Read(node, "text", 0, nullptr)};
            if (string.text)
                strings.push_back(string);
            else if (!stands_in)
                Msg("! [%s] string table entry[%s] doesn't have a translation (no 'text' tag)", name.c_str(),
                    string.id ? string.id : "");
        }

        Converter converter{name, page_of_file(xml.Encoding(), strings, of, name, !stands_in), of.page, page, !stands_in};
        file.texts.reserve(strings.size());
        xr_string text;
        for (const Written& string : strings)
        {
            if (!converter.Convert(string, text) && stands_in)
                continue;
            if (!file.texts.insert_or_assign(shared_str{string.id}, with_marks(text, string.id)).second && !stands_in)
                Msg("* String table override [%s]", string.id ? string.id : "");
        }
    }
    return files;
}
} // namespace Localization
