#pragma once
#ifndef xr_iniH
#define xr_iniH

#include <memory>
#include <string_view>

#include "xrCore/xrstring.h"
#include "xrCore/_flags.h"
#include "xrCore/_color.h"
#include "xrCore/_vector2.h"
#include "xrCore/_vector3d.h"
#include "xrCore/_vector4.h"
#include "xrCore/clsid.h"
#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_vector.h"

// The engine settings file, and the names it had before (as OpenXRay): an installation or an
// addon that still ships an old one is read from it.
constexpr pcstr GRIZZLY_INI_FILE = "grizzly.ltx";
constexpr pcstr GRIZZLY_INI_FILE_LEGACY[] = { "openxray.ltx" };

// refs
class CInifile;
struct xr_token;
class IReader;

class CInifile
{
public:
    struct Item
    {
        shared_str first;
        shared_str second;
        Item()
            : first(nullptr), second(nullptr)
              {};
    };

    using Items = xr_vector<Item>;

    struct Sect
    {
        static constexpr u32 NO_LINE = u32(-1);

        shared_str Name;
        Items Data;

        // The line of that name in Data. Every line added to Data is told to index_line, and what moves them is
        // followed by rebuild_index.
        [[nodiscard]] u32 find_line(pcstr line) const;
        void index_line(u32 line);

        // XMS: layer that produced the section; per-item layers appear only
        // after a cross-layer merge (parallel to Data, else empty).
        u16 xms_layer{0};
        // XMS: made by a module's item, which that module's own overlay may define again
        bool xms_item{false};
        // XMS: made while a module's items were applied, for the rows they add (a craft recipe, a
        // scene's HUD, a list): that module's own overlay may say more of it, and nothing is said
        bool xms_rows{false};
        xr_vector<u16> XmsItemLayers;
        // XMS: the parents the section names after ':', in order, and the keys it says itself - by a
        // line of its own, a merge into it or a directive on it - rather than copied from them when it
        // was read. A module's change of a parent's key reaches the keys a section does not say itself;
        // a key a directive took away is its own as well. Kept only while modules are active, and
        // only for a section with parents.
        xr_vector<shared_str> XmsParents;
        xr_vector<shared_str> XmsOwn;

        bool line_exist(pcstr line, pcstr* value = nullptr);
        void rebuild_index();
        bool xms_own(const shared_str& key) const;
        void xms_note_own(const shared_str& key);

    private:
        // Open addressing over the hashes the lines' names carry: a slot is the line's number and one, 0 is free. A
        // short section has none and is looked through.
        static constexpr size_t LOOKED_THROUGH = 8;
        xr_vector<u16> m_slots;
        xr_vector<u32> m_wide_slots; // instead of those, past 65534 lines
        [[nodiscard]] u32 find_line(pcstr line, size_t length, u32 hash) const;
        void put_line(u32 line);
    };

    // Sections by name.
    struct SectionHash
    {
        using is_transparent = void;
        size_t operator()(std::string_view name) const noexcept;
        size_t operator()(const Sect* section) const noexcept { return section->Name._get()->dwHash; }
    };
    struct SectionEqual
    {
        using is_transparent = void;
        static std::string_view name(const Sect* section) { return { section->Name.c_str(), section->Name.size() }; }
        static std::string_view name(std::string_view text) { return text; }
        bool operator()(const auto& a, const auto& b) const { return name(a) == name(b); }
    };
    using SectionIndex = phmap::flat_hash_set<Sect*, SectionHash, SectionEqual>;

    using Root = xr_vector<Sect*>;

    static CInifile* Create(pcstr fileName, bool readOnly = true);
    static void Destroy(CInifile*);
    static bool isBool(pcstr str)
    {
        return xr_strcmp(str, "on") == 0 || xr_strcmp(str, "yes") == 0 || xr_strcmp(str, "true") == 0 || xr_strcmp(str, "1") == 0;
    }

private:
    enum
    {
        eSaveAtEnd = 1 << 0,
        eReadOnly = 1 << 1,
        eOverrideNames = 1 << 2,
    };
    Flags8 m_flags;
    xr_string m_file_name;
    Root DATA;
    xr_vector<xr_string> m_includes;
    SectionIndex m_sectionIndex;
    // XMS: the configs it was read from by their paths under $game_config$ (noted only while a module
    // may patch them), and whether the modules' patches of those files changed it
    xr_vector<xr_string> m_xmsFiles;
    bool m_xmsPatched{false};
    // XMS: parent -> the sections that name it, made at the first change that has to reach them
    xr_flat_hash_map<shared_str, xr_vector<shared_str>, std::hash<shared_str>> m_xmsChildren;
    bool m_xmsChildrenMade{false};
    // XMS: a module's items are being applied: what is made now is theirs
    bool m_xmsItemStage{false};
    // The ini whose sections DATA holds while this one has changed none of them (share_sections).
    std::shared_ptr<const CInifile> m_sharedSource;
    u32 m_revision{next_revision()};

    static u32 next_revision() noexcept;
    // Comes first in whatever changes a section.
    void own_sections();

    void Load(IReader* F, pcstr path);
    void insert_section(Sect* section);
    Sect* find_section(pcstr section) const;
    void xms_note_child(const Sect& section);
    void xms_reach_children(const Sect& changed, const shared_str& key);

public:
    CInifile(IReader* F, pcstr path = nullptr);

    CInifile(pcstr fileName, bool readOnly = true,
             bool loadAtStart = true, bool saveAtEnd = true,
             u32 sect_count = 0);

    virtual ~CInifile();

    // XMS patch/overlay API. Deliberately ignores the read-only flag: it runs
    // during composition, before the game reads anything (and on a config a
    // module patches, once it has been read). A change reaches the sections
    // that inherit the key from the changed one. `layer` is the layer a change
    // is attributed to; left out, the one of the file being read.
    static constexpr u16 XmsFileLayer = u16(-1);
    // Returns true when the key existed before (old value in old_value).
    bool xms_set_line(pcstr S, pcstr L, pcstr V, shared_str* old_value = nullptr, u16 layer = XmsFileLayer);
    bool xms_remove_line(pcstr S, pcstr L);
    bool xms_remove_section(pcstr S);
    // Creates an empty section (optionally inheriting comma-separated parents
    // resolved against this ini). No-op when the section exists.
    bool xms_create_section(pcstr S, pcstr parents_csv, u16 layer = XmsFileLayer);
    // The section was made by a module's item: that module's own overlay may define it again.
    void xms_mark_item_section(pcstr S);
    void xms_item_stage(bool on) noexcept { m_xmsItemStage = on; }
    // Parses a physical file into this ini with cross-layer merge semantics.
    void xms_load_overlay(pcstr physical_path);
    // VFS flavour for files living inside game archives (compat item sections).
    void xms_load_overlay(IReader* R, pcstr name, pcstr base_dir);
    // Applies what modules patch of the configs it was read from (`#file`); a read-only ini read
    // from files does it by itself once it has been read whole.
    void xms_apply_file_patches();
    // It is read from this file too: what modules patch of the file reaches it.
    void xms_note_file(pcstr path);
    const xr_vector<xr_string>& xms_files() const { return m_xmsFiles; }
    bool xms_patched() const { return m_xmsPatched; }

protected:
    void xms_set_patched(bool patched) noexcept { m_xmsPatched = patched; }

public:

    // Reads the sections of source instead of copies of them until this ini changes one: the first change copies
    // them. source is never changed while an ini reads it.
    void share_sections(std::shared_ptr<const CInifile> source);

    // Another number after every change, and one no other ini has: what was read under it still holds. Never zero.
    [[nodiscard]] u32 revision() const noexcept { return m_revision; }

    bool save_as(pcstr new_fname = nullptr);
    void save_as(IWriter& writer, bool bcheck = false) const;
    void save_at_end(bool b) noexcept { m_flags.set(eSaveAtEnd, b); }
    void set_readonly(bool b) noexcept { m_flags.set(eReadOnly, b); }
    void set_override_names(bool b) noexcept { m_flags.set(eOverrideNames, b); }
    pcstr fname() const noexcept { return m_file_name.c_str(); }
    Sect& r_section(pcstr S) const;
    Sect& r_section(const shared_str& S) const;
    bool line_exist(pcstr S, pcstr L)const;
    bool line_exist(const shared_str& S, const shared_str& L)const;
    u32 line_count(pcstr S) const;
    u32 line_count(const shared_str& S) const;
    u32 section_count() const;
    bool section_exist(pcstr S) const;
    bool section_exist(const shared_str& S) const;
    Root& sections()
    {
        own_sections();
        return DATA;
    }
    // Section lookup goes through m_sectionIndex, not through DATA, so anything that
    // replaces DATA wholesale has to say so - otherwise every section silently
    // stops existing.
    void rebuild_section_index();
    Root const& sections() const { return DATA; }

    // Generic reading templated functions
    template<typename T>
    T read(pcstr section, pcstr line) const;

    template<typename T>
    T read(const shared_str& section, pcstr line) const
    {
        return read<T>(section.c_str(), line);
    }

    template<typename T>
    bool try_read(T& outValue, pcstr section, pcstr line) const;

    template<typename T>
    bool try_read(T& outValue, const shared_str& section, pcstr line) const
    {
        return try_read<T>(outValue, section.c_str(), line);
    }

    // Returns value if it exist, or returns default value
    template<typename T>
    T read_if_exists(pcstr section, pcstr line, T defaultValue) const
    {
        if (line_exist(section, line))
        {
            return read<T>(section, line);
        }
        return defaultValue;
    }

    template<typename T>
    T read_if_exists(const shared_str& section, pcstr line, T defaultValue) const
    {
        return read_if_exists<T>(section.c_str(), line, defaultValue);
    }

    // Returns true if value is exist and assigns it or returns false. The type is the variable's: one that is named asks
    // for the overloads above, whose first argument may be a variable too.
    template<typename... Named, typename T>
    requires(sizeof...(Named) == 0)
    bool read_if_exists(T& outValue, pcstr section, pcstr line) const
    {
        if (line_exist(section, line))
        {
            outValue = read<T>(section, line);
            return true;
        }
        return false;
    }

    template<typename... Named, typename T>
    requires(sizeof...(Named) == 0)
    bool read_if_exists(T& outValue, const shared_str& section, pcstr line) const
    {
        return read_if_exists(outValue, section.c_str(), line);
    }

    // Returns true if value or fallback value exist, crashes otherwise
    template<typename... Named, typename T>
    requires(sizeof...(Named) == 0)
    bool read_if_exists(T& outValue, pcstr section, pcstr line, pcstr line2, bool at_least_one = false) const
    {
        if (line_exist(section, line))
        {
            outValue = read<T>(section, line);
            return true;
        }
        if (line_exist(section, line2))
        {
            outValue = read<T>(section, line2);
            return true;
        }
        if (at_least_one)
            outValue = read<T>(section, line); // provoke crash
        return false;
    }

    template<typename... Named, typename T>
    requires(sizeof...(Named) == 0)
    bool read_if_exists(T& outValue, const shared_str& section, pcstr line, pcstr line2, bool at_least_one = false) const
    {
        return read_if_exists(outValue, section.c_str(), line, line2, at_least_one);
    }

    template<typename T>
    bool try_read_if_exists(T& outValue, pcstr section, pcstr line) const
    {
        if (line_exist(section, line))
        {
            return try_read<T>(outValue, section, line);
        }
        return false;
    }

    template<typename T>
    bool try_read_if_exists(T& outValue, const shared_str& section, pcstr line) const
    {
        return try_read_if_exists(outValue, section.c_str(), line);
    }

    // Generic reading functions
    CLASS_ID r_clsid(pcstr S, pcstr L) const;
    CLASS_ID r_clsid(const shared_str& S, pcstr L) const { return r_clsid(S.c_str(), L); }
    pcstr r_string(pcstr S, pcstr L) const; // Left quotes in place
    pcstr r_string(const shared_str& S, pcstr L) const { return r_string(S.c_str(), L); } // Left quotes in place
    shared_str r_string_wb(pcstr S, pcstr L) const; // Remove quotes
    shared_str r_string_wb(const shared_str& S, pcstr L) const { return r_string_wb(S.c_str(), L); } // Remove quotes
    u8 r_u8(pcstr S, pcstr L) const;
    u8 r_u8(const shared_str& S, pcstr L) const { return r_u8(S.c_str(), L); }
    u16 r_u16(pcstr S, pcstr L) const;
    u16 r_u16(const shared_str& S, pcstr L) const { return r_u16(S.c_str(), L); }
    u32 r_u32(pcstr S, pcstr L) const;
    u32 r_u32(const shared_str& S, pcstr L) const { return r_u32(S.c_str(), L); }
    u64 r_u64(pcstr S, pcstr L) const;
    s8 r_s8(pcstr S, pcstr L) const;
    s8 r_s8(const shared_str& S, pcstr L) const { return r_s8(S.c_str(), L); }
    s16 r_s16(pcstr S, pcstr L) const;
    s16 r_s16(const shared_str& S, pcstr L) const { return r_s16(S.c_str(), L); }
    s32 r_s32(pcstr S, pcstr L) const;
    s32 r_s32(const shared_str& S, pcstr L) const { return r_s32(S.c_str(), L); }
    s64 r_s64(pcstr S, pcstr L) const;
    float r_float(pcstr S, pcstr L) const;
    float r_float(const shared_str& S, pcstr L) const { return r_float(S.c_str(), L); }
    Fcolor r_fcolor(pcstr S, pcstr L) const;
    Fcolor r_fcolor(const shared_str& S, pcstr L) const { return r_fcolor(S.c_str(), L); }
    u32 r_color(pcstr S, pcstr L) const;
    u32 r_color(const shared_str& S, pcstr L) const { return r_color(S.c_str(), L); }
    Ivector2 r_ivector2(pcstr S, pcstr L) const;
    Ivector2 r_ivector2(const shared_str& S, pcstr L) const { return r_ivector2(S.c_str(), L); }
    Ivector3 r_ivector3(pcstr S, pcstr L) const;
    Ivector3 r_ivector3(const shared_str& S, pcstr L) const { return r_ivector3(S.c_str(), L); }
    Ivector4 r_ivector4(pcstr S, pcstr L) const;
    Ivector4 r_ivector4(const shared_str& S, pcstr L) const { return r_ivector4(S.c_str(), L); }
    Fvector2 r_fvector2(pcstr S, pcstr L) const;
    Fvector2 r_fvector2(const shared_str& S, pcstr L) const { return r_fvector2(S.c_str(), L); }
    Fvector3 r_fvector3(pcstr S, pcstr L) const;
    Fvector3 r_fvector3(const shared_str& S, pcstr L) const { return r_fvector3(S.c_str(), L); }
    Fvector4 r_fvector4(pcstr S, pcstr L) const;
    Fvector4 r_fvector4(const shared_str& S, pcstr L) const { return r_fvector4(S.c_str(), L); }
    bool r_bool(pcstr S, pcstr L) const;
    bool r_bool(const shared_str& S, pcstr L) const { return r_bool(S.c_str(), L); }
    int r_token(pcstr S, pcstr L, const xr_token* token_list) const;
    bool r_line(pcstr S, int L, pcstr* N, pcstr* V) const;
    bool r_line(const shared_str& S, int L, pcstr* N, pcstr* V) const;

    void w_include(pcstr include);
    void w_string(pcstr S, pcstr L, pcstr V, pcstr comment = nullptr);
    void w_u8(pcstr S, pcstr L, u8 V, pcstr comment = nullptr);
    void w_u16(pcstr S, pcstr L, u16 V, pcstr comment = nullptr);
    void w_u32(pcstr S, pcstr L, u32 V, pcstr comment = nullptr);
    void w_u64(pcstr S, pcstr L, u64 V, pcstr comment = nullptr);
    void w_s64(pcstr S, pcstr L, s64 V, pcstr comment = nullptr);
    void w_s8(pcstr S, pcstr L, s8 V, pcstr comment = nullptr);
    void w_s16(pcstr S, pcstr L, s16 V, pcstr comment = nullptr);
    void w_s32(pcstr S, pcstr L, s32 V, pcstr comment = nullptr);
    void w_float(pcstr S, pcstr L, float V, pcstr comment = nullptr);
    void w_fcolor(pcstr S, pcstr L, const Fcolor& V, pcstr comment = nullptr);
    void w_color(pcstr S, pcstr L, u32 V, pcstr comment = nullptr);
    void w_ivector2(pcstr S, pcstr L, const Ivector2& V, pcstr comment = nullptr);
    void w_ivector3(pcstr S, pcstr L, const Ivector3& V, pcstr comment = nullptr);
    void w_ivector4(pcstr S, pcstr L, const Ivector4& V, pcstr comment = nullptr);
    void w_fvector2(pcstr S, pcstr L, const Fvector2& V, pcstr comment = nullptr);
    void w_fvector3(pcstr S, pcstr L, const Fvector3& V, pcstr comment = nullptr);
    void w_fvector4(pcstr S, pcstr L, const Fvector4& V, pcstr comment = nullptr);
    void w_bool(pcstr S, pcstr L, bool V, pcstr comment = nullptr);

    void remove_line(pcstr S, pcstr L);
    void remove_include(pcstr include);
};

#define READ_IF_EXISTS(ltx, method, section, name, default_value) \
    (((ltx)->line_exist(section, name)) ? ((ltx)->method(section, name)) : (default_value))

// Main configuration file
extern CInifile const* pSettings;
extern CInifile const* pSettingsGrizzly;

#endif //__XR_INI_H__
