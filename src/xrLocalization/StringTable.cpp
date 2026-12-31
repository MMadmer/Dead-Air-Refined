// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "StringTable.h"

#include "Languages.h"
#include "TableCache.h"
#include "TextFiles.h"

#include "xrCommon/xr_set.h"
#include "xrCore/XMS/xms_core.h"
#include "xrCore/XMS/xms_names.h"

#include <algorithm>
#include <limits>

namespace
{
using Localization::TextFile;

// log lines per pair of modules; the ledger and xms_report.json carry every id
constexpr u32 kClashLines = 16;

// One name, two modules: the ledger row and a log line, each said once per start however often the table
// is read (a language switch reads it again).
void report_clashes(const STRING_TABLE_CLASHES& clashes)
{
    static xr_set<xr_string> said;
    struct Pair
    {
        shared_str loser, winner;
        u32 count{0};
    };
    xr_vector<Pair> pairs;
    for (const STRING_TABLE_CLASH& clash : clashes)
    {
        xr_string key = xr_string(clash.id.c_str()) + '\n' + clash.loser.c_str() + '\n' + clash.winner.c_str();
        if (!said.insert(std::move(key)).second)
            continue;
        const xr_string loser = xr_string(clash.loser.c_str()) + " (" + clash.loser_file.c_str() + ")";
        const xr_string winner = xr_string(clash.winner.c_str()) + " (" + clash.winner_file.c_str() + ")";
        XMS::AddConflict(XMS::ConflictKind::Name, (xr_string("string ") + clash.id.c_str()).c_str(), loser.c_str(),
            winner.c_str());
        auto pair = std::ranges::find_if(
            pairs, [&clash](const Pair& p) { return p.loser == clash.loser && p.winner == clash.winner; });
        if (pair == pairs.end())
        {
            pairs.push_back({clash.loser, clash.winner});
            pair = pairs.end() - 1;
        }
        if (++pair->count <= kClashLines)
            Msg("! XMS: string [%s] of module [%s] (%s) is defined again by module [%s] (%s), later in the load order"
                " - its text is the one shown", clash.id.c_str(), clash.loser.c_str(), clash.loser_file.c_str(),
                clash.winner.c_str(), clash.winner_file.c_str());
    }
    for (const Pair& pair : pairs)
        if (pair.count > kClashLines)
            Msg("! XMS: ... and %u more string id(s) of module [%s] defined again by module [%s] (xms_conflicts)",
                pair.count - kClashLines, pair.loser.c_str(), pair.winner.c_str());
    if (!pairs.empty())
        XMS::WriteReport();
}

// The files of the language in use laid over each other. One module's id that a module later in the load order defines
// again is one name taken by two.
void lay_own(const xr_vector<TextFile>& files, STRING_TABLE_MAP& strings, STRING_TABLE_CLASHES& clashes)
{
    xr_flat_hash_map<shared_str, std::pair<size_t, unsigned>> module_owner; // the file that defined an id last
    for (size_t f = 0; f < files.size(); ++f)
    {
        const TextFile& file = files[f];
        for (const auto& [id, value] : file.texts)
        {
            if (const size_t over = XMS::Names::Redefines(module_owner, id, f, file.layer); over != XMS::Names::None)
            {
                const TextFile& was = files[over];
                clashes.push_back({id, XMS::OwnerName(XMS::ModuleOfLayer(was.layer)), was.name.c_str(),
                    XMS::OwnerName(XMS::ModuleOfLayer(file.layer)), file.name.c_str()});
            }
            if (!strings.insert_or_assign(id, value).second)
                Msg("* String table override [%s]", id.c_str());
        }
    }
}

// The files of a language that stands in for what the table has no text for yet.
void lay_under(const xr_vector<TextFile>& files, STRING_TABLE_MAP& strings)
{
    STRING_TABLE_MAP own;
    for (const TextFile& file : files)
        for (const auto& [id, value] : file.texts)
            own.insert_or_assign(id, value);
    for (const auto& [id, value] : own)
        strings.try_emplace(id, value);
}

xr_vector<Localization::Language> asked_languages()
{
    xr_vector<Localization::Language> asked;
    for (const xr_string& folder : Localization::order(Localization::current().folder))
        asked.push_back(Localization::language(folder));
    // The page of the one in use may be what localization.ltx makes it.
    asked.front() = Localization::current();
    return asked;
}
} // namespace

CStringTable& StringTable()
{
    static CStringTable string_table;
    return string_table;
}

xr_unique_ptr<STRING_TABLE_DATA> CStringTable::pData{};
u32 CStringTable::LanguageID = std::numeric_limits<u32>::max();
string32 CStringTable::LanguageIDInLTX{};
xr_vector<xr_token> CStringTable::languagesToken;
u32 CStringTable::revision;

void CStringTable::Destroy()
{
    pData.reset(nullptr);

    for (auto& token : languagesToken)
    {
        auto tokenName = const_cast<char*>(token.name);
        xr_free(tokenName);
    }

    languagesToken.clear();
}

void CStringTable::rescan()
{
    if (!pData)
    {
        Destroy();
        Init();
    }
}

void CStringTable::Init()
{
    if (pData)
        return;

    pData = xr_make_unique<STRING_TABLE_DATA>();

    Localization::find_languages();
    languagesToken.clear();
    for (const Localization::Language& language : Localization::languages())
        languagesToken.emplace_back(xr_strdup(language.folder.c_str()), int(languagesToken.size()));
    languagesToken.emplace_back(nullptr, -1);

    SetLanguage();
    ReadTexts();

    // The menu of the original names Windows where it leaves to the system.
    if (const auto desktop = pData->m_StringTable.find("ui_mm_quit2desktop"); desktop != pData->m_StringTable.end())
    {
        const STRING_VALUE words = desktop->second;
        pData->m_StringTable.insert_or_assign("ui_mm_quit2windows", words);
    }

    if (!translate("st_currency", pData->m_sCurrency) &&
        !translate("ui_st_money_descr", pData->m_sCurrency) && // OGSR
        !translate("ui_st_money_regional", pData->m_sCurrency)) // xp-dev
    {
        pData->m_sCurrency = pSettingsGrizzly->read_if_exists<pcstr>("gameplay", "currency", "RU");
    }

    ++revision;
}

void CStringTable::ReadTexts()
{
    const xr_vector<Localization::Language> asked = asked_languages();
    const CodePage page = Localization::current().page;

    string_path name, path;
    xr_sprintf(name, "string-table-%s.cache", pData->m_sLanguage.c_str());
    FS.update_path(path, "$app_data_root$", name);

    const u32 signature = Localization::TableCache::signature_of(asked, page);
    STRING_TABLE_CLASHES clashes;
    if (!Localization::TableCache::load(path, signature, pData->m_StringTable, clashes))
    {
        lay_own(Localization::read_texts(asked.front(), page, false), pData->m_StringTable, clashes);
        for (size_t i = 1; i < asked.size(); ++i)
            lay_under(Localization::read_texts(asked[i], page, true), pData->m_StringTable);
        Localization::TableCache::save(path, signature, pData->m_StringTable, clashes);
    }
    report_clashes(clashes);
    Msg("StringTable: loaded %zu files", Localization::text_files(pData->m_sLanguage.c_str()).size());
}

void CStringTable::SetLanguage()
{
    cpcstr defined_language = pSettings->r_string("string_table", "language");
    cpcstr defined_prefix   = pSettings->r_string("string_table", "font_prefix");
    const std::string_view prefix = defined_prefix ? defined_prefix : "";

    // Before introducing a console command to change the language,
    // mods used to change localization.ltx. We detect that
    // by saving the last value in LanguageIDInLTX
    if (LanguageID != std::numeric_limits<u32>::max() && xr_strcmp(LanguageIDInLTX, defined_language) == 0)
    {
        pData->m_sLanguage = languagesToken.at(LanguageID).name;
        const bool as_in_ltx = pData->m_sLanguage == defined_language;
        Localization::choose(pData->m_sLanguage.c_str(), as_in_ltx ? std::optional(prefix) : std::nullopt);
    }
    else
    {
        pData->m_sLanguage = defined_language;

        const auto it = std::ranges::find_if(
            languagesToken, [](const xr_token& token) { return token.name && pData->m_sLanguage == token.name; });

        R_ASSERT3(it != languagesToken.end(), "Check localization.ltx! Current language: ", pData->m_sLanguage.c_str());
        if (it != languagesToken.end())
            LanguageID = it->id;
        Localization::choose(pData->m_sLanguage.c_str(), prefix);
    }
    xr_strcpy(LanguageIDInLTX, defined_language);
    pData->m_fontPrefix = Localization::current().font_prefix.c_str();
}

shared_str CStringTable::GetCurrentLanguage() const
{
    return pData ? pData->m_sLanguage : nullptr;
}

shared_str CStringTable::GetCurrentFontPrefix() const
{
    return pData ? pData->m_fontPrefix : nullptr;
}

CodePage CStringTable::GetCodePage() const { return TextPage(); }

shared_str CStringTable::GetCurrency() const
{
    return pData ? pData->m_sCurrency : "RU";
}

xr_token* CStringTable::GetLanguagesToken() const { return languagesToken.data(); }

void CStringTable::ReloadLanguage()
{
    if (0 == xr_strcmp(languagesToken.at(LanguageID).name, pData->m_sLanguage.c_str()))
        return;

    Destroy();
    Init();
}

STRING_VALUE CStringTable::translate(const STRING_ID& str_id) const
{
    if (!pData)
        return str_id;

    const auto it = pData->m_StringTable.find(str_id);
    return it != pData->m_StringTable.end() ? it->second : str_id;
}

STRING_VALUE CStringTable::translate(const STRING_ID& str_id, const STRING_ID& str_id2) const
{
    STRING_VALUE out = str_id;
    if (!translate(str_id, out))
        translate(str_id2, out);
    return out;
}

bool CStringTable::translate(const STRING_ID& str_id, STRING_VALUE& out) const
{
    if (!pData)
        return false;

    const auto it = pData->m_StringTable.find(str_id);
    if (it == pData->m_StringTable.end())
        return false;
    out = it->second;
    return true;
}

bool CStringTable::has_translation(const STRING_ID& str_id) const
{
    if (!pData)
        return false;

    return pData->m_StringTable.contains(str_id);
}

bool CStringTable::TranslateIfId(const xr_string& text, xr_string& out) const
{
    if (text.empty() || text.size() > 128 || text.find_first_of(" \t\n") != xr_string::npos)
        return false;
    STRING_VALUE translated;
    if (!translate(text.c_str(), translated))
        return false;
    out = translated.c_str() ? translated.c_str() : "";
    return true;
}

namespace Localization
{
void tell_missing()
{
    // In UTF-8 every text is there, those too that cannot stand in.
    constexpr CodePage page = CodePage::Utf8;
    const xr_vector<Language> asked = asked_languages();
    STRING_TABLE_MAP had;
    for (const TextFile& file : read_texts(asked.front(), page, true))
        had.insert(file.texts.begin(), file.texts.end());

    size_t missing = 0;
    for (size_t i = 1; i < asked.size(); ++i)
        for (const TextFile& file : read_texts(asked[i], page, true))
        {
            xr_vector<pcstr> names;
            for (const auto& [id, value] : file.texts)
                if (id.size() && had.try_emplace(id, value).second)
                    names.push_back(id.c_str());
            if (names.empty())
                continue;
            missing += names.size();
            std::ranges::sort(names, [](const pcstr a, const pcstr b) { return xr_strcmp(a, b) < 0; });

            Msg("- [%s" DELIMITER "%s] %zu", asked[i].folder.c_str(), file.name.c_str(), names.size());
            constexpr size_t width = 120;
            xr_string line;
            for (const pcstr name : names)
            {
                if (!line.empty() && line.size() + xr_strlen(name) > width)
                {
                    Msg("    %s", line.c_str());
                    line.clear();
                }
                line.append(line.empty() ? "" : " ").append(name);
            }
            Msg("    %s", line.c_str());
        }
    Msg("- text_missing: [%s] lacks %zu text(s) the other languages have", current().folder.c_str(), missing);
}
} // namespace Localization
