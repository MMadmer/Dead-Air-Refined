//////////////////////////////////////////////////////////////////////////
// string_table.h: таблица строк, используемых в игре
//////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_string.h"
#include "xrCore/Text/CodePage.h"
#include "xrCore/xrstring.h"
#include "xrCore/xr_token.h"

using STRING_ID = shared_str;
using STRING_VALUE = shared_str;

using STRING_TABLE_MAP = xr_flat_hash_map<STRING_ID, STRING_VALUE>;

// A string id one module defines and a module later in the load order defines again: the later text is the
// one shown (the fold order), and both owners are said.
struct STRING_TABLE_CLASH
{
    shared_str id;
    shared_str loser, loser_file;
    shared_str winner, winner_file;
};
using STRING_TABLE_CLASHES = xr_vector<STRING_TABLE_CLASH>;

struct STRING_TABLE_DATA
{
    shared_str m_fontPrefix;
    shared_str m_sLanguage;
    shared_str m_sCurrency;
    STRING_TABLE_MAP m_StringTable;
};

class CStringTable final
{
public:
    void Init();
    static void Destroy();

    [[nodiscard]]
    STRING_VALUE translate(const STRING_ID& str_id) const;

    [[nodiscard]]
    STRING_VALUE translate(const STRING_ID& str_id, const STRING_ID& str_id2) const; // returns str_id if no translation found

    bool translate(const STRING_ID& str_id, STRING_VALUE& out) const;

    [[nodiscard]]
    bool has_translation(const STRING_ID& str_id) const;

    // A caption an author wrote: an id, or the text itself. True with the translation when it reads like an id (no blanks,
    // 128 characters at most) and the table has it. Any other text is not looked up, for that would keep it as an id.
    bool TranslateIfId(const xr_string& text, xr_string& out) const;

    // The translation as a format of its values, 1023 characters of the result at most.
    [[nodiscard]]
    xr_string Format(pcstr id, auto... values) const
    {
        string1024 text{};
        xr_sprintf(text, sizeof(text), translate(id).c_str(), values...);
        return text;
    }

    void rescan();

    void ReloadLanguage();

    // Raised every time the strings are read: whoever keeps a translation asks for it again.
    static u32 Revision() { return revision; }

    shared_str GetCurrentLanguage() const;
    bool IsRussian() const;
    shared_str GetCurrentFontPrefix() const;
    CodePage GetCodePage() const; // of the texts of the language in use
    shared_str GetCurrency() const;
    xr_token* GetLanguagesToken() const;

    // Puts the marks of actions' keys (TextSigns.h) in place of $$ACTION_<name>$$; `id` names the string in the log.
    static STRING_VALUE ParseLine(pcstr str, pcstr id);

    static u32 LanguageID;
    static string32 LanguageIDInLTX;

private:
    void Load(LPCSTR xml_file, STRING_TABLE_MAP& strings);
    bool LoadCache(pcstr cachePath, u32 signature, STRING_TABLE_MAP& strings, STRING_TABLE_CLASHES& clashes);
    void SaveCache(pcstr cachePath, u32 signature, const STRING_TABLE_MAP& strings, const STRING_TABLE_CLASHES& clashes);
    void FillLanguageToken();
    void SetLanguage();

    static u32 revision;
    static xr_unique_ptr<STRING_TABLE_DATA> pData;
    static xr_vector<xr_token> languagesToken;
};

CStringTable& StringTable();
