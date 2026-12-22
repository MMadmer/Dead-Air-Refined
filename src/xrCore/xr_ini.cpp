#include "stdafx.h"

#include "FileSystem.h"
#include "xrCore/xr_token.h"
#include "xrCore/XMS/xms_core.h"
#include "xrCore/XMS/xms_inherit.h"
#include "xrCore/XMS/xms_ltx.h"

XRCORE_API CInifile const* pSettings = nullptr;
XRCORE_API CInifile const* pSettingsAuth = nullptr;
XRCORE_API CInifile const* pSettingsGrizzly = nullptr;

#if !defined(XR_PLATFORM_WINDOWS)
#include <stdint.h>
#define MSVCRT_EINVAL	22
#define MSVCRT_ERANGE	34

#define MSVCRT_UI64_MAX   (((uint64_t)0xffffffff << 32) | 0xffffffff)

/**
 * from wine@dlls/msvcrt/string.c
 *
 * @param fileName
 * @param readOnly
 * @return
 */
int _cdecl _i64toa_s(int64_t value, char *str, size_t size, int radix)
{
    uint64_t val;
    unsigned int digit;
    int is_negative;
    char buffer[65], *pos;
    size_t len;

    if (!(str != nullptr))
        return MSVCRT_EINVAL;
    if (!(size > 0))
        return MSVCRT_EINVAL;
    if (!(radix >= 2 && radix <= 36))
    {
        str[0] = '\0';
        return MSVCRT_EINVAL;
    }

    if (value < 0 && radix == 10)
    {
        is_negative = 1;
        val = -value;
    }
    else
    {
        is_negative = 0;
        val = value;
    }

    pos = buffer + 64;
    *pos = '\0';

    do
    {
        digit = val % radix;
        val /= radix;

        if (digit < 10)
            *--pos = '0' + digit;
        else
            *--pos = 'a' + digit - 10;
    } while (val != 0);

    if (is_negative)
        *--pos = '-';

    len = buffer + 65 - pos;
    if (len > size)
    {
        size_t i;
        char *p = str;

        /* Copy the temporary buffer backwards up to the available number of
         * characters. Don't copy the negative sign if present. */

        if (is_negative)
        {
            p++;
            size--;
        }

        for (pos = buffer + 63, i = 0; i < size; i++)
            *p++ = *pos--;

        str[0] = '\0';
        return MSVCRT_ERANGE;
    }

    memcpy(str, pos, len);
    return 0;
}

int _cdecl _ui64toa_s(uint64_t value, char *str, size_t size, int radix)
{
    char buffer[65], *pos;
    int digit;

    if (!(str != nullptr))
        return MSVCRT_EINVAL;
    if (!(size > 0))
        return MSVCRT_EINVAL;
    if (!(radix >= 2 && radix <= 36))
    {
        str[0] = '\0';
        return MSVCRT_EINVAL;
    }

    pos = buffer + 64;
    *pos = '\0';

    do
    {
        digit = value % radix;
        value /= radix;

        if (digit < 10)
            *--pos = '0' + digit;
        else
            *--pos = 'a' + digit - 10;
    } while (value != 0);

    if (static_cast<size_t>(buffer - pos + 65) > size)
    {
        return MSVCRT_EINVAL;
    }

    memcpy(str, pos, buffer - pos + 65);
    return 0;
}

LARGE_INTEGER _cdecl _atoi64(const char *str)
{
    ULARGE_INTEGER RunningTotal = 0;
    char bMinus = 0;

    while (*str == ' ' || (*str >= '\011' && *str <= '\015'))
    {
        str++;
    } /* while */

    if (*str == '+')
        str++;
    else if (*str == '-')
    {
        bMinus = 1;
        str++;
    } /* if */

    while (*str >= '0' && *str <= '9')
    {
        RunningTotal = RunningTotal * 10 + *str - '0';
        str++;
    } /* while */

    return bMinus ? -RunningTotal : RunningTotal;
}

uint64_t _cdecl _strtoui64_l(const char *nptr, char **endptr, int base, locale_t locale)
{
    BOOL negative = FALSE;
    uint64_t ret = 0;

    if (!(nptr != nullptr))
        return 0;
    if (!(base == 0 || base >= 2))
        return 0;
    if (!(base <= 36))
        return 0;

    while (isspace(*nptr))
        nptr++;

    if (*nptr == '-')
    {
        negative = TRUE;
        nptr++;
    }
    else if (*nptr == '+')
        nptr++;

    if ((base == 0 || base == 16) && *nptr == '0' && tolower(*(nptr + 1)) == 'x')
    {
        base = 16;
        nptr += 2;
    }

    if (base == 0)
    {
        if (*nptr == '0')
            base = 8;
        else
            base = 10;
    }

    while (*nptr)
    {
        char cur = tolower(*nptr);
        int v;

        if (isdigit(cur))
        {
            if (cur >= '0' + base)
                break;
            v = *nptr - '0';
        }
        else
        {
            if (cur < 'a' || cur >= 'a' + base - 10)
                break;
            v = cur - 'a' + 10;
        }

        nptr++;

        if (ret > MSVCRT_UI64_MAX / base || ret * base > MSVCRT_UI64_MAX - v)
            ret = MSVCRT_UI64_MAX;
        else
            ret = ret * base + v;
    }

    if (endptr)
        *endptr = (char*) nptr;

    return negative ? -ret : ret;
}

uint64_t _cdecl _strtoui64(const char *nptr, char **endptr, int base)
{
    return _strtoui64_l(nptr, endptr, base, nullptr);
}
#endif

CInifile* CInifile::Create(pcstr fileName, bool readOnly)
{
    return xr_new<CInifile>(fileName, readOnly);
}

void CInifile::Destroy(CInifile* ini) { xr_delete(ini); }

bool sect_pred(const CInifile::Sect* x, pcstr val)
{
    return xr_strcmp(x->Name.c_str(), val) < 0;
}

bool item_pred(const CInifile::Item& x, pcstr val)
{
    if (!x.first || !val)
        return x.first < val;
    return xr_strcmp(x.first.c_str(), val) < 0;
}

XRCORE_API bool _parse(pstr dest, pcstr src)
{
    bool bInsideSTR = false;
    if (src)
    {
        while (*src)
        {
            if (isspace((u8)*src))
            {
                if (bInsideSTR)
                {
                    *dest++ = *src++;
                    continue;
                }

                while (*src && isspace(*src))
                    ++src;

                continue;
            }

            if (*src == '"')
                bInsideSTR = !bInsideSTR;

            *dest++ = *src++;
        }
    }
    *dest = 0;
    return bInsideSTR;
}

XRCORE_API void _decorate(pstr dest, pcstr src)
{
    if (src)
    {
        bool bInsideSTR = false;
        while (*src)
        {
            if (*src == ',')
            {
                if (bInsideSTR)
                    *dest++ = *src++;
                else
                {
                    *dest++ = *src++;
                    *dest++ = ' ';
                }

                continue;
            }
            if (*src == '"')
                bInsideSTR = !bInsideSTR;

            *dest++ = *src++;
        }
    }
    *dest = 0;
}
//------------------------------------------------------------------------------

bool CInifile::Sect::line_exist(pcstr line, pcstr* value)
{
    const auto item = LineIndex.find(line);
    if (item == LineIndex.end())
        return false;

    if (value)
        *value = Data[item->second].second.c_str();
    return true;
}

void CInifile::Sect::rebuild_index()
{
    LineIndex.clear();
    LineIndex.reserve(Data.size());
    for (u32 index = 0; index < Data.size(); ++index)
    {
        if (Data[index].first)
            LineIndex.emplace(Data[index].first.c_str(), index);
    }
}

bool CInifile::Sect::xms_own(const shared_str& key) const
{
    return std::find(XmsOwn.begin(), XmsOwn.end(), key) != XmsOwn.end();
}

void CInifile::Sect::xms_note_own(const shared_str& key)
{
    if (key.c_str() && !xms_own(key))
        XmsOwn.push_back(key);
}

namespace
{
// The config as XMS::PropagateKey asks it.
struct IniInheritance
{
    using Name = shared_str;
    using Node = CInifile::Sect;
    using Value = shared_str;
    using Children = xr_flat_hash_map<shared_str, xr_vector<shared_str>, std::hash<shared_str>>;
    using Sections = xr_flat_hash_map<pcstr, CInifile::Sect*, CInifile::Sect::StringHash, CInifile::Sect::StringEqual>;

    const Children& children_of;
    const Sections& sections;

    const xr_vector<shared_str>* children(const Name& name) const
    {
        const auto found = children_of.find(name);
        return found != children_of.end() ? &found->second : nullptr;
    }
    Node* find(const Name& name) const
    {
        if (!name.c_str())
            return nullptr;
        const auto found = sections.find(name.c_str());
        return found != sections.end() ? found->second : nullptr;
    }
    const xr_vector<shared_str>& parents(const Node& section) const { return section.XmsParents; }
    bool own(const Node& section, const Name& key) const
    {
        if (section.xms_own(key))
            return true;
        // an inventory icon is its texture and its rectangle on it together: a section that states its own
        // rectangle keeps the texture it had when a parent's texture changes, or it would show its cells of
        // another picture
        static const shared_str texture("icons_texture"), x("inv_grid_x"), y("inv_grid_y");
        return key == texture && (section.xms_own(x) || section.xms_own(y));
    }
    bool get(const Node& section, const Name& key, Value& value) const
    {
        const auto found = section.LineIndex.find(key.c_str());
        if (found == section.LineIndex.end())
            return false;
        value = section.Data[found->second].second;
        return true;
    }
    void put(Node& section, const Name& key, const Value& value, const Node& from) const
    {
        // the value keeps the layer it has where it comes from, so a later merge still weighs it right
        u16 layer = from.xms_layer;
        if (const auto at = from.LineIndex.find(key.c_str()); at != from.LineIndex.end() && at->second < from.XmsItemLayers.size())
            layer = from.XmsItemLayers[at->second];
        if (const auto found = section.LineIndex.find(key.c_str()); found != section.LineIndex.end())
        {
            section.Data[found->second].second = value;
            if (found->second < section.XmsItemLayers.size())
                section.XmsItemLayers[found->second] = layer;
            return;
        }
        CInifile::Item item;
        item.first = key;
        item.second = value;
        section.Data.push_back(item);
        if (!section.XmsItemLayers.empty())
            section.XmsItemLayers.push_back(layer);
        section.LineIndex.emplace(section.Data.back().first.c_str(), static_cast<u32>(section.Data.size() - 1));
    }
    void take(Node& section, const Name& key) const
    {
        const auto found = section.LineIndex.find(key.c_str());
        if (found == section.LineIndex.end())
            return;
        const u32 index = found->second;
        section.Data.erase(section.Data.begin() + index);
        if (index < section.XmsItemLayers.size())
            section.XmsItemLayers.erase(section.XmsItemLayers.begin() + index);
        section.rebuild_index();
    }
};
} // namespace
//------------------------------------------------------------------------------

CInifile::CInifile(IReader* F, pcstr path, allow_include_func_t allow_include_func)
{
    m_file_name[0] = 0;
    m_flags.zero();
    m_flags.set(eSaveAtEnd, false);
    m_flags.set(eReadOnly, true);
    m_flags.set(eOverrideNames, false);
    Load(F, path, allow_include_func);
}

CInifile::CInifile(pcstr fileName, bool readOnly, bool loadAtStart, bool saveAtEnd, u32 sect_count, allow_include_func_t allow_include_func)
{
    if (fileName && strstr(fileName, "system"))
        Msg("-----loading %s", fileName);

    m_file_name[0] = 0;
    m_flags.zero();
    if (fileName)
        xr_strcpy(m_file_name, sizeof m_file_name, fileName);

    m_flags.set(eSaveAtEnd, saveAtEnd);
    m_flags.set(eReadOnly, readOnly);

    if (loadAtStart)
    {
        IReader* R = FS.r_open(fileName);
        if (R)
        {
            const xr_string path = EFS_Utils::ExtractFilePath(m_file_name);
            if (sect_count)
                DATA.reserve(sect_count);
            xms_note_file(fileName);
            XMS::PushLtxFile(fileName);
            Load(R, path.c_str(), allow_include_func);
            XMS::PopLtxFile();
            FS.r_close(R);
            // what modules patch of these files, once they are read whole - never into an ini the game
            // writes back, which would save the patch into the player's file
            if (readOnly)
                xms_apply_file_patches();
        }
    }
}

CInifile::~CInifile()
{
    ZoneScoped;

    if (!m_flags.test(eReadOnly) && m_flags.test(eSaveAtEnd) && !save_as())
        Log("!Can't save inifile:", m_file_name);

    if (m_sharedSource)
        return;
    xr_set<Sect*> releasedSections;
    for (auto* val : DATA)
    {
        // A malformed legacy INI can expose the same owned section more than once.
        if (!val || !releasedSections.insert(val).second)
            continue;
        xr_delete(val);
    }
}

static void insert_item(CInifile::Sect* tgt, const CInifile::Item& I)
{
    if (I.first)
    {
        const auto existing = tgt->LineIndex.find(I.first.c_str());
        if (existing != tgt->LineIndex.end())
        {
            tgt->Data[existing->second].second = I.second;
            if (!tgt->XmsItemLayers.empty())
                tgt->XmsItemLayers[existing->second] = tgt->xms_layer;
            return;
        }
    }

    tgt->Data.push_back(I);
    // keep the per-item layer mirror in sync once a merge materialized it
    if (!tgt->XmsItemLayers.empty())
        tgt->XmsItemLayers.push_back(tgt->xms_layer);
    if (I.first)
        tgt->LineIndex.emplace(tgt->Data.back().first.c_str(), static_cast<u32>(tgt->Data.size() - 1));
}

// Cross-layer section merge: additive keys append, colliding keys resolve by
// layer priority, every resolution lands in the XMS ledger. Consumes src; the
// keys it carried go to `keys`, for the sections that inherit them.
static void xms_merge_section(CInifile::Sect* dst, CInifile::Sect* src, xr_vector<shared_str>& keys)
{
    const u16 src_layer = src->xms_layer;
    if (dst->XmsItemLayers.empty())
        dst->XmsItemLayers.assign(dst->Data.size(), dst->xms_layer);
    // a merge is the section saying those keys itself: every key of a source without parents, the
    // source's own lines of one with them
    const bool src_says_all = src->XmsParents.empty();

    string512 subject, loser, winner;
    for (const CInifile::Item& item : src->Data)
    {
        if (!item.first)
            continue;
        keys.push_back(item.first);
        if (!dst->XmsParents.empty() && (src_says_all || src->xms_own(item.first)))
            dst->xms_note_own(item.first);
        const auto found = dst->LineIndex.find(item.first.c_str());
        if (found == dst->LineIndex.end())
        {
            dst->Data.push_back(item);
            dst->XmsItemLayers.push_back(src_layer);
            dst->LineIndex.emplace(dst->Data.back().first.c_str(), static_cast<u32>(dst->Data.size() - 1));
            continue;
        }
        const u32 index = found->second;
        const u16 old_layer = dst->XmsItemLayers[index];
        // cut to the buffers: an overlay's value is as long as its author made it
        snprintf(subject, sizeof subject, "%s.%s", dst->Name.c_str(), item.first.c_str());
        if (src_layer >= old_layer)
        {
            snprintf(loser, sizeof loser, "layer %u = %s", u32(old_layer),
                dst->Data[index].second.c_str() ? dst->Data[index].second.c_str() : "");
            snprintf(winner, sizeof winner, "layer %u = %s", u32(src_layer), item.second.c_str() ? item.second.c_str() : "");
            dst->Data[index].second = item.second;
            dst->XmsItemLayers[index] = src_layer;
        }
        else
        {
            snprintf(loser, sizeof loser, "layer %u = %s", u32(src_layer), item.second.c_str() ? item.second.c_str() : "");
            snprintf(winner, sizeof winner, "layer %u = %s", u32(old_layer),
                dst->Data[index].second.c_str() ? dst->Data[index].second.c_str() : "");
        }
        XMS::AddConflict(XMS::ConflictKind::LtxKey, subject, loser, winner);
    }
    dst->xms_layer = std::max(dst->xms_layer, src_layer);
    xr_delete(src);
}

void CInifile::insert_section(Sect* section)
{
    own_sections();
    std::sort(section->Data.begin(), section->Data.end(), [](const Item& left, const Item& right)
    {
        if (!left.first)
            return !!right.first;
        if (!right.first)
            return false;
        return xr_strcmp(left.first.c_str(), right.first.c_str()) < 0;
    });
    section->rebuild_index();
    section->xms_layer = XMS::CurrentLtxLayer();

    if (Sect* existing = find_section(section->Name.c_str()))
    {
        // same layer = a genuine data bug, keep the historic hard stop - unless
        // the section is one the module's item made and its own overlay says
        // more of; different layers = the XMS cross-mod merge path
        const bool same_layer = existing->xms_layer == section->xms_layer;
        if (!XMS::LtxMergeEnabled() || (same_layer && !existing->xms_item && !existing->xms_rows))
            xrDebug::Fatal(DEBUG_INFO, "Duplicate section '%s' found.", section->Name.c_str());
        else
        {
            if (same_layer && existing->xms_item)
            {
                const XMS::Module* owner = XMS::ModuleOfLayer(section->xms_layer);
                pcstr file = XMS::CurrentLtxFile();
                if (owner && 0 == _strnicmp(file, owner->root.c_str(), owner->root.size()))
                    file += owner->root.size();
                Msg("! XMS: [%s] section [%s] is defined by an item and by %s: the file's keys win",
                    owner ? owner->id.c_str() : "?", section->Name.c_str(), file);
            }
            // a second file of the module defining it again is the data bug it always was
            existing->xms_item = existing->xms_rows = false;
            xr_vector<shared_str> keys;
            xms_merge_section(existing, section, keys);
            for (const shared_str& key : keys)
                xms_reach_children(*existing, key);
            return;
        }
    }

    const auto position = std::lower_bound(DATA.begin(), DATA.end(), section->Name.c_str(), sect_pred);
    DATA.insert(position, section);
    m_sectionIndex.emplace(section->Name.c_str(), section);
    xms_note_child(*section);
    if (section->xms_layer)
        XMS::NoteSectionCreated(*this, section->Name, section->xms_layer);
}

void CInifile::xms_note_file(pcstr path)
{
    if (!XMS::WantLtxFiles())
        return;
    xr_string relative;
    if (XMS::ConfigRelative(path, relative))
        m_xmsFiles.emplace_back(std::move(relative));
}

void CInifile::xms_note_child(const Sect& section)
{
    if (!m_xmsChildrenMade)
        return;
    for (const shared_str& parent : section.XmsParents)
        m_xmsChildren[parent].push_back(section.Name);
}

void CInifile::xms_reach_children(const Sect& changed, const shared_str& key)
{
    if (!m_xmsChildrenMade)
    {
        m_xmsChildrenMade = true;
        for (const Sect* section : DATA)
            if (section)
                xms_note_child(*section);
    }
    if (m_xmsChildren.empty() || !key.c_str())
        return;
    IniInheritance model{m_xmsChildren, m_sectionIndex};
    XMS::PropagateKey(model, changed.Name, key);
}

void CInifile::xms_apply_file_patches()
{
    own_sections();
    if (m_xmsFiles.empty() || !XMS::HasFilePatches())
        return;
    std::sort(m_xmsFiles.begin(), m_xmsFiles.end());
    m_xmsFiles.erase(std::unique(m_xmsFiles.begin(), m_xmsFiles.end()), m_xmsFiles.end());
    if (XMS::ApplyFilePatches(*this, m_xmsFiles))
        m_xmsPatched = true;
}

void CInifile::rebuild_section_index()
{
    own_sections();
    m_sectionIndex.clear();
    m_sectionIndex.reserve(DATA.size());
    for (auto* section : DATA)
    {
        if (section)
            m_sectionIndex.emplace(section->Name.c_str(), section);
    }
}

void CInifile::share_sections(std::shared_ptr<const CInifile> source)
{
    if (!m_sharedSource)
    {
        xr_set<Sect*> releasedSections;
        for (auto* val : DATA)
        {
            if (val && releasedSections.insert(val).second)
                xr_delete(val);
        }
    }
    DATA = source->DATA;
    m_sectionIndex.clear();
    m_xmsChildren.clear();
    m_xmsChildrenMade = false;
    m_sharedSource = std::move(source);
}

void CInifile::own_sections()
{
    if (!m_sharedSource)
        return;
    // A copy shares the interned strings of its source, so the line index's keys stay valid. A section listed twice
    // stays one section.
    xr_flat_hash_map<const Sect*, Sect*> copies;
    for (auto*& section : DATA)
    {
        if (!section)
            continue;
        Sect*& copy = copies[section];
        if (!copy)
            copy = xr_new<Sect>(*section);
        section = copy;
    }
    m_sharedSource.reset();
    rebuild_section_index();
}

CInifile::Sect* CInifile::find_section(pcstr section) const
{
    if (m_sharedSource)
        return m_sharedSource->find_section(section);
    // A script asking about a nil section is a question, not a fault: se_artefact.script
    // passes the `hit_absorbation_sect` of a base artefact that does not exist (the
    // af_*_1_af_aac containers have no af_*_1), and the hash of a null string took the
    // whole game down where "no such section" was the honest answer.
    if (!section)
        return nullptr;
    const auto found = m_sectionIndex.find(section);
    return found != m_sectionIndex.end() ? found->second : nullptr;
}

IC bool is_empty_line_now(IReader* F)
{
    char* a0 = (char*)F->pointer() - 4;
    char* a1 = (char*)F->pointer() - 3;
    char* a2 = (char*)F->pointer() - 2;
    char* a3 = (char*)F->pointer() - 1;

    return *a0 == 13 && *a1 == 10 && *a2 == 13 && *a3 == 10;
};

void CInifile::Load(IReader* F, pcstr path, allow_include_func_t allow_include_func)
{
    own_sections();
    ZoneScoped;

    R_ASSERT(F);
    Sect* Current = nullptr;
    string4096 str;
    string4096 str2;

    bool bInsideSTR = false;
    // what a section inherits and what it says itself matter only to a module's later change
    const bool track = XMS::Active();

    while (!F->eof())
    {
        F->r_string(str, sizeof str);
        _Trim(str);
        pstr comm = strchr(str, ';');
        pstr comm_1 = strchr(str, '/');

        if (comm_1 && *(comm_1 + 1) == '/' && (!comm || (comm && comm_1 < comm)))
        {
            comm = comm_1;
        }

#ifdef DEBUG
        pstr comment = nullptr;
        (void)comment;
#endif
        if (comm)
        {
            //."bla-bla-bla;nah-nah-nah"
            char quot = '"';
            bool in_quot = false;

            pcstr q1 = strchr(str, quot);
            if (q1 && q1 < comm)
            {
                pcstr q2 = strchr(++q1, quot);
                if (q2 && q2 > comm)
                    in_quot = true;
            }

            if (!in_quot)
            {
                *comm = 0;
#ifdef DEBUG
                comment = comm + 1;
#endif
            }
        }

        if (str[0] && _Trim(str)[0] == '#' && strstr(str, "#include")) // handle includes
        {
            string_path inc_name;
            R_ASSERT(path && path[0]);
            // #include_optional: an include that is allowed to be absent. A base config can
            // reference a separately-installed addon's file without making the game refuse to
            // start once the addon is removed (ported from the sibling engine, 0788e01). The
            // plain #include branch matches this too (substring), so tell them apart by name.
            const bool optionalInclude = strstr(str, "#include_optional") != nullptr;
            if (_GetItem(str, 1, inc_name, '"'))
            {
                string_path fn, inc_path, folder;
                strconcat(sizeof(fn), fn, path, inc_name);
                xr_split_folder(fn, inc_path, folder);
                xr_strcat(inc_path, sizeof(inc_path), folder);

                const auto loadFile = [&](const string_path _fn, const string_path name)
                {
                    if (!allow_include_func || allow_include_func(_fn))
                    {
                        IReader* I = FS.r_open(_fn);
#ifndef XR_PLATFORM_WINDOWS // XXX: replace with runtime check for case-sensitivity
                        if (!I)
                        {
                            xr_fs_nostrlwr(inc_name);
                            strconcat(fn, path, inc_name);
                            I = FS.r_open(fn);
                        }
#endif
                        if (optionalInclude && !I)
                        {
                            Msg("~ optional include skipped: %s", name);
                            return;
                        }
                        R_ASSERT3(I, "Can't find include file:", name);
                        xms_note_file(_fn);
                        XMS::PushLtxFile(_fn);
                        Load(I, inc_path, allow_include_func);
                        XMS::PopLtxFile();
                        FS.r_close(I);
                    }
                };

                if (strstr(inc_name, "*.ltx"))
                {
                    // file_list matches by file NAME - a mask like "subdir\*.ltx" passed whole
                    // silently loaded zero files. Split the directory prefix off into the path.
                    string_path inc_dir, mask;
                    xr_strcpy(inc_dir, inc_path);
                    xr_strcpy(mask, inc_name);
                    if (pstr last_sep = strrchr(mask, _DELIMITER))
                    {
                        *last_sep = 0;
                        xr_strcat(inc_dir, mask);
                        xr_strcat(inc_dir, DELIMITER);
                        xr_strcpy(mask, last_sep + 1);
                    }

                    FS_FileSet fset;
                    FS.file_list(fset, inc_dir, FS_ListFiles, mask);

                    for (FS_FileSet::iterator it = fset.begin(); it != fset.end(); it++)
                    {
                        LPCSTR _name = it->name.c_str();
                        string_path _fn;
                        strconcat(sizeof(_fn), _fn, inc_dir, _name);
                        loadFile(_fn, _name);
                    }
                }
                else
                    loadFile(fn, inc_name);
            }
        }
        else if (str[0] && str[0] == '[') // new section ?
        {
            // insert previous filled section
            if (Current)
            {
                insert_section(Current);
            }
            Current = xr_new<Sect>();
            Current->Name = nullptr;
            // start new section
            R_ASSERT3(strchr(str, ']'), "Bad ini section found: ", str);
            pcstr inherited_names = strstr(str, "]:");
            if (inherited_names)
            {
                VERIFY2(m_flags.test(eReadOnly), "Allow for readonly mode only.");
                inherited_names += 2;
                u32 cnt = _GetItemCount(inherited_names);
                u32 total_count = 0;
                u32 k = 0;
                for (k = 0; k < cnt; ++k)
                {
                    string512 tmp;
                    _GetItem(inherited_names, k, tmp);
                    Sect& inherited_section = r_section(tmp);
                    total_count += inherited_section.Data.size();
                }

                Current->Data.reserve(Current->Data.size() + total_count);

                for (k = 0; k < cnt; ++k)
                {
                    string512 tmp;
                    _GetItem(inherited_names, k, tmp);
                    Sect& inherited_section = r_section(tmp);
                    if (track)
                        Current->XmsParents.push_back(inherited_section.Name);
                    for (auto it = inherited_section.Data.begin(); it != inherited_section.Data.end(); ++it)
                        insert_item(Current, *it);
                }
            }
            *strchr(str, ']') = 0;
            Current->Name = xr_strlwr(str + 1);
        }
        else // name = value
        {
            if (Current)
            {
                string4096 value_raw;
                char* name = str;
                char* t = strchr(name, '=');
                if (t)
                {
                    *t = 0;
                    _Trim(name);
                    ++t;
                    xr_strcpy(value_raw, t);
                    bInsideSTR = _parse(str2, value_raw);
                    if (bInsideSTR) // multiline str value
                    {
                        string4096 prevStr;
                        xr_strcpy(prevStr, str2);

                        bool incorrectFormat = false;
                        const size_t prevPos = F->tell();
                        while (bInsideSTR)
                        {
                            xr_strcat(value_raw, sizeof value_raw, "\r\n");
                            string4096 str_add_raw;
                            F->r_string(str_add_raw, sizeof str_add_raw);

                            cpstr sectionNameTester = strchr(str_add_raw, '[');
                            if (sectionNameTester)
                            {
                                if (strchr(sectionNameTester, ']'))
                                {
                                    // That's a new section name! This is 100% error!
                                    incorrectFormat = true;
                                }
                            }

                            if (!(xr_strlen(value_raw) + xr_strlen(str_add_raw) < sizeof value_raw)
                                || incorrectFormat)
                            {
                                Msg("! Incorrect inifile format: section[%s], variable[%s]. Odd number of quotes "
                                    "(\") found, but "
                                    "should be even. Trimming it to the first new line.",
                                    Current->Name.c_str(), name);
                                _Trim(prevStr, '\"');
                                xr_strcpy(str2, prevStr);
                                F->seek(prevPos);
                                break;
                            }

                            xr_strcat(value_raw, sizeof value_raw, str_add_raw);
                            bInsideSTR = _parse(str2, value_raw);
                            if (bInsideSTR)
                            {
                                if (is_empty_line_now(F))
                                    xr_strcat(value_raw, sizeof value_raw, "\r\n");
                            }
                        }
                    }
                }
                else
                {
                    _Trim(name);
                    str2[0] = 0;
                }

                Item I;
                I.first = name[0] ? name : nullptr;
                I.second = str2[0] ? str2 : nullptr;
                //#ifdef DEBUG
                // I.comment = m_flags.test(eReadOnly)?0:comment;
                //#endif

                if (m_flags.test(eReadOnly))
                {
                    if (I.first.c_str())
                        insert_item(Current, I);
                }
                else
                {
                    if (I.first.c_str() || I.second.c_str()
                        //#ifdef DEBUG
                        // || *I.comment
                        //#endif
                        )
                        insert_item(Current, I);
                }
                if (track && I.first.c_str() && !Current->XmsParents.empty())
                    Current->XmsOwn.push_back(I.first);
            }
        }
    }
    if (Current)
        insert_section(Current);
}

void CInifile::save_as(IWriter& writer, bool bcheck) const
{
    string4096 temp, val;
    for (const auto& include : m_includes)
    {
        strconcat(temp, "#include \"", include.c_str(), "\"");
        writer.w_string(temp);
    }

    if (!m_includes.empty())
        writer.w_string(" ");

    for (auto r_it = DATA.begin(); r_it != DATA.end(); ++r_it)
    {
        xr_sprintf(temp, sizeof temp, "[%s]", (*r_it)->Name.c_str());
        writer.w_string(temp);
        if (bcheck)
        {
            xr_sprintf(temp, sizeof temp, "; %d %d %d", (*r_it)->Name._get()->dwCRC,
                (*r_it)->Name._get()->dwReference.load(std::memory_order_relaxed),
                (*r_it)->Name._get()->dwLength);
            writer.w_string(temp);
        }

        for (auto s_it = (*r_it)->Data.begin(); s_it != (*r_it)->Data.end(); ++s_it)
        {
            const Item& I = *s_it;
            if (I.first.c_str())
            {
                if (I.second.c_str())
                {
                    _decorate(val, I.second.c_str());
                    // only name and value
                    xr_sprintf(temp, sizeof temp, "%8s%-32s = %-32s", " ", I.first.c_str(), val);
                }
                else
                {
                    // only name
                    xr_sprintf(temp, sizeof temp, "%8s%-32s = ", " ", I.first.c_str());
                }
            }
            else
            {
                // no name, so no value
                temp[0] = 0;
            }
            _TrimRight(temp);
            if (temp[0])
                writer.w_string(temp);
        }
        writer.w_string(" ");
    }
}

bool CInifile::save_as(pcstr new_fname)
{
    // save if needed
    if (new_fname && new_fname[0])
        xr_strcpy(m_file_name, sizeof m_file_name, new_fname);

    R_ASSERT(m_file_name[0]);
    convert_path_separators(m_file_name);

    // w_open_ex opens with SH_DENYWR, so anything else holding the file refuses it - and the
    // writer that comes back then swallows every byte instead of failing, which is a settings
    // save that reports success and changes nothing. The new-game screen lost its whole choice
    // that way: faction, start and modes were written, saved, and never reached the file, so
    // the game started with none of them. The plain writer does not deny-share, so a refusal
    // is retried through it, and a save that is genuinely lost says so instead of pretending.
    IWriter* F = FS.w_open_ex(m_file_name);
    if (F && !F->valid())
    {
        FS.w_close(F);
        F = FS.w_open(m_file_name);
    }
    if (!F)
        return false;
    if (!F->valid())
    {
        FS.w_close(F);
        Msg("! Could not write '%s' - it is held open elsewhere. Settings were NOT saved.", m_file_name);
        return false;
    }

    save_as(*F);
    FS.w_close(F);
    return true;
}

bool CInifile::section_exist(pcstr S) const
{
    return find_section(S);
}

bool CInifile::line_exist(pcstr S, pcstr L) const
{
    Sect* section = find_section(S);
    if (!section)
        return false;
    return section->line_exist(L);
}

u32 CInifile::line_count(pcstr Sname) const
{
    Sect& S = r_section(Sname);
    u32 C = 0;
    for (const auto& item : S.Data)
        if (item.first.c_str())
            C++;
    return C;
}

u32 CInifile::section_count() const { return DATA.size(); }
//--------------------------------------------------------------------------------------
CInifile::Sect& CInifile::r_section(const shared_str& S) const { return r_section(S.c_str()); }
bool CInifile::line_exist(const shared_str& S, const shared_str& L)const { return line_exist(S.c_str(), L.c_str()); }
u32 CInifile::line_count(const shared_str& S) const { return line_count(S.c_str()); }
bool CInifile::section_exist(const shared_str& S) const { return section_exist(S.c_str()); }
//--------------------------------------------------------------------------------------
// Read functions
//--------------------------------------------------------------------------------------
CInifile::Sect& CInifile::r_section(pcstr S) const
{
    const pcstr fileName = m_file_name[0] ? m_file_name : "<memory>";
    CHECK_OR_EXIT(S && S[0], make_string("Can't read an unnamed section from '%s'.", fileName));

    char section[256];
    xr_strcpy(section, sizeof section, S);
    xr_strlwr(section);
    Sect* found = find_section(section);
    CHECK_OR_EXIT(found, make_string("Can't find section '%s' in '%s'.", S, fileName));
    return *found;
}

pcstr CInifile::r_string(pcstr S, pcstr L) const
{
    Sect const& I = r_section(S);
    const pcstr fileName = m_file_name[0] ? m_file_name : "<memory>";
    CHECK_OR_EXIT(L && L[0], make_string("Can't read an unnamed variable from section [%s] in '%s'.", S, fileName));

    const auto item = I.LineIndex.find(L);
    if (item != I.LineIndex.end())
        return I.Data[item->second].second.c_str();

    xrDebug::DoExit(make_string("Can't find variable '%s' in section [%s] in '%s'.", L, S, fileName));
}

shared_str CInifile::r_string_wb(pcstr S, pcstr L) const
{
    pcstr _base = r_string(S, L);

    if (!_base)
        return shared_str(nullptr);

    string4096 _original;
    xr_strcpy(_original, sizeof _original, _base);
    u32 _len = xr_strlen(_original);
    if (0 == _len)
        return shared_str("");
    if ('"' == _original[_len - 1])
        _original[_len - 1] = 0; // skip end
    if ('"' == _original[0])
        return shared_str(&_original[0] + 1); // skip begin
    return shared_str(_original);
}

u8 CInifile::r_u8(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    return u8(atoi(C));
}

u16 CInifile::r_u16(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    return u16(atoi(C));
}

u32 CInifile::r_u32(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    return u32(atoi(C));
}

u64 CInifile::r_u64(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
#ifndef _EDITOR
    return _strtoui64(C, nullptr, 10);
#else
    return (u64)_atoi64(C);
#endif
}

s64 CInifile::r_s64(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    return _atoi64(C);
}

s8 CInifile::r_s8(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    return s8(atoi(C));
}

s16 CInifile::r_s16(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    return s16(atoi(C));
}

s32 CInifile::r_s32(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    return s32(atoi(C));
}

float CInifile::r_float(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    return float(atof(C));
}

Fcolor CInifile::r_fcolor(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    Fcolor V = {0, 0, 0, 0};
    sscanf(C, "%f,%f,%f,%f", &V.r, &V.g, &V.b, &V.a);
    return V;
}

u32 CInifile::r_color(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    u32 r = 0, g = 0, b = 0, a = 255;
    sscanf(C, "%u,%u,%u,%u", &r, &g, &b, &a);
    return color_rgba(r, g, b, a);
}

Ivector2 CInifile::r_ivector2(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    Ivector2 V = {0, 0};
    sscanf(C, "%d,%d", &V.x, &V.y);
    return V;
}

Ivector3 CInifile::r_ivector3(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    Ivector V = {0, 0, 0};
    sscanf(C, "%d,%d,%d", &V.x, &V.y, &V.z);
    return V;
}

Ivector4 CInifile::r_ivector4(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    Ivector4 V = {0, 0, 0, 0};
    sscanf(C, "%d,%d,%d,%d", &V.x, &V.y, &V.z, &V.w);
    return V;
}

Fvector2 CInifile::r_fvector2(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    Fvector2 V = {0.f, 0.f};
    sscanf(C, "%f,%f", &V.x, &V.y);
    return V;
}

Fvector3 CInifile::r_fvector3(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    Fvector3 V = {0.f, 0.f, 0.f};
    sscanf(C, "%f,%f,%f", &V.x, &V.y, &V.z);
    return V;
}

Fvector4 CInifile::r_fvector4(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    Fvector4 V = {0.f, 0.f, 0.f, 0.f};
    sscanf(C, "%f,%f,%f,%f", &V.x, &V.y, &V.z, &V.w);
    return V;
}

bool CInifile::r_bool(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    VERIFY2(C && xr_strlen(C) <= 5, make_string("\"%s\" is not a valid bool value, section[%s], line[%s]", C, S, L));
    char B[8];
    xr_strcpy(B, 7, C);
    B[7] = 0;
    xr_strlwr(B);
    return isBool(B);
}

CLASS_ID CInifile::r_clsid(pcstr S, pcstr L) const
{
    pcstr C = r_string(S, L);
    return TEXT2CLSID(C);
}

int CInifile::r_token(pcstr S, pcstr L, const xr_token* token_list) const
{
    pcstr C = r_string(S, L);
    for (int i = 0; token_list[i].name; i++)
        if (!xr_stricmp(C, token_list[i].name))
            return token_list[i].id;
    return 0;
}

bool CInifile::r_line(pcstr S, int L, pcstr* N, pcstr* V) const
{
    Sect& SS = r_section(S);
    if (L >= (int)SS.Data.size() || L < 0)
        return false;
    for (auto I = SS.Data.cbegin(); I != SS.Data.cend(); ++I)
        if (!L--)
        {
            *N = I->first.c_str();
            *V = I->second.c_str();
            return true;
        }
    return false;
}

bool CInifile::r_line(const shared_str& S, int L, pcstr* N, pcstr* V) const { return r_line(S.c_str(), L, N, V); }
//--------------------------------------------------------------------------------------------------------
// Write functions
//--------------------------------------------------------------------------------------
void CInifile::w_include(cpcstr include)
{
    m_includes.emplace_back(include);
}

void CInifile::w_string(pcstr S, pcstr L, pcstr V, pcstr comment)
{
    own_sections();
    R_ASSERT(!m_flags.test(eReadOnly));

    // section
    string256 sect;
    _parse(sect, S);
    xr_strlwr(sect);

    if (!section_exist(sect))
    {
        Sect* NEW = xr_new<Sect>();
        NEW->Name = sect;
        insert_section(NEW);
    }

    // parse line/value
    string4096 line;
    _parse(line, L);
    string4096 value;
    _parse(value, V);

    // duplicate & insert
    Item I;
    Sect& data = r_section(sect);
    I.first = line[0] ? line : nullptr;
    I.second = value[0] ? value : nullptr;

    //#ifdef DEBUG
    // I.comment = (comment?comment:0);
    //#endif
    const auto existing = data.LineIndex.find(I.first.c_str());
    if (existing != data.LineIndex.end())
    {
        bool b = m_flags.test(eOverrideNames);
        R_ASSERT2(b, make_string("name[%s] already exist in section[%s]", line, sect).c_str());
        data.Data[existing->second] = I;
        data.rebuild_index();
    }
    else
    {
        const auto position = std::lower_bound(data.Data.begin(), data.Data.end(), I.first.c_str(), item_pred);
        // keep the XMS layer mirror aligned with the shifted indices
        if (!data.XmsItemLayers.empty())
            data.XmsItemLayers.insert(data.XmsItemLayers.begin() + (position - data.Data.begin()), data.xms_layer);
        data.Data.insert(position, I);
        data.rebuild_index();
    }
}

// ---- XMS patch/overlay API -------------------------------------------------

bool CInifile::xms_set_line(pcstr S, pcstr L, pcstr V, shared_str* old_value, u16 layer)
{
    own_sections();
    if (layer == XmsFileLayer)
        layer = XMS::CurrentLtxLayer();
    Sect* section = find_section(S);
    if (!section)
    {
        section = xr_new<Sect>();
        section->Name = S;
        section->xms_layer = layer;
        section->xms_rows = m_xmsItemStage;
        const auto position = std::lower_bound(DATA.begin(), DATA.end(), section->Name.c_str(), sect_pred);
        DATA.insert(position, section);
        m_sectionIndex.emplace(section->Name.c_str(), section);
        if (layer)
            XMS::NoteSectionCreated(*this, section->Name, layer);
    }
    const shared_str key(L);
    bool existed = false;
    const auto existing = section->LineIndex.find(L);
    if (existing != section->LineIndex.end())
    {
        if (old_value)
            *old_value = section->Data[existing->second].second;
        section->Data[existing->second].second = V && V[0] ? V : nullptr;
        if (existing->second < section->XmsItemLayers.size())
            section->XmsItemLayers[existing->second] = layer;
        existed = true;
    }
    else
    {
        Item item;
        item.first = key;
        item.second = V && V[0] ? V : nullptr;
        section->Data.push_back(item);
        if (!section->XmsItemLayers.empty())
            section->XmsItemLayers.push_back(layer);
        section->LineIndex.emplace(section->Data.back().first.c_str(), static_cast<u32>(section->Data.size() - 1));
    }
    if (!section->XmsParents.empty())
        section->xms_note_own(key);
    xms_reach_children(*section, key);
    return existed;
}

bool CInifile::xms_remove_line(pcstr S, pcstr L)
{
    own_sections();
    Sect* section = find_section(S);
    if (!section)
        return false;
    const auto existing = section->LineIndex.find(L);
    if (existing == section->LineIndex.end())
        return false;
    const u32 index = existing->second;
    const shared_str key = section->Data[index].first;
    section->Data.erase(section->Data.begin() + index);
    if (index < section->XmsItemLayers.size())
        section->XmsItemLayers.erase(section->XmsItemLayers.begin() + index);
    section->rebuild_index();
    // taken away here, so a later change of a parent does not bring it back
    if (!section->XmsParents.empty())
        section->xms_note_own(key);
    xms_reach_children(*section, key);
    return true;
}

bool CInifile::xms_remove_section(pcstr S)
{
    own_sections();
    Sect* section = find_section(S);
    if (!section)
        return false;
    m_sectionIndex.erase(section->Name.c_str());
    XMS::NoteSectionCreated(*this, section->Name, 0);
    const auto it = std::find(DATA.begin(), DATA.end(), section);
    if (it != DATA.end())
        DATA.erase(it);
    xr_delete(section);
    return true;
}

bool CInifile::xms_create_section(pcstr S, pcstr parents_csv, u16 layer)
{
    own_sections();
    if (section_exist(S))
        return true;
    Sect* section = xr_new<Sect>();
    section->Name = S;
    section->xms_layer = layer == XmsFileLayer ? XMS::CurrentLtxLayer() : layer;
    section->xms_rows = m_xmsItemStage;
    if (parents_csv && parents_csv[0])
    {
        const u32 count = _GetItemCount(parents_csv);
        for (u32 k = 0; k < count; ++k)
        {
            string512 parent;
            _GetItem(parents_csv, k, parent);
            if (!section_exist(parent))
            {
                Msg("! XMS: [%s] cannot inherit missing section [%s]", S, parent);
                xr_delete(section);
                return false;
            }
            const Sect& from = r_section(parent);
            section->XmsParents.push_back(from.Name);
            for (const Item& item : from.Data)
                insert_item(section, item);
        }
    }
    const auto position = std::lower_bound(DATA.begin(), DATA.end(), section->Name.c_str(), sect_pred);
    DATA.insert(position, section);
    m_sectionIndex.emplace(section->Name.c_str(), section);
    xms_note_child(*section);
    if (section->xms_layer)
        XMS::NoteSectionCreated(*this, section->Name, section->xms_layer);
    return true;
}

void CInifile::xms_mark_item_section(pcstr S)
{
    own_sections();
    if (Sect* section = find_section(S))
        section->xms_item = true;
}

void CInifile::xms_load_overlay(pcstr physical_path)
{
    own_sections();
    FILE* f = fopen(physical_path, "rb");
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    const long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len <= 0)
    {
        fclose(f);
        return;
    }
    char* buffer = xr_alloc<char>(size_t(len) + 1);
    const size_t got = fread(buffer, 1, size_t(len), f);
    fclose(f);
    buffer[got] = 0;

    const xr_string dir = EFS_Utils::ExtractFilePath(physical_path);
    IReader reader(buffer, got);
    xms_note_file(physical_path);
    XMS::PushLtxFile(physical_path);
    Load(&reader, dir.c_str(), nullptr);
    XMS::PopLtxFile();
    xr_free(buffer);
}

// VFS flavour: overlay a file that lives inside the game archives (the physical-path
// variant above cannot fopen those). Used by the Refined compat layer to add its own item
// sections without overriding any DA file.
void CInifile::xms_load_overlay(IReader* R, pcstr name, pcstr base_dir)
{
    own_sections();
    if (!R || !R->length())
        return;
    if (base_dir && name && !strchr(name, ':'))
    {
        string_path full;
        strconcat(sizeof full, full, base_dir, name);
        xms_note_file(full);
    }
    XMS::PushLtxFile(name);
    Load(R, base_dir, nullptr);
    XMS::PopLtxFile();
}

void CInifile::w_u8(pcstr S, pcstr L, u8 V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%d", V);
    w_string(S, L, temp, comment);
}
void CInifile::w_u16(pcstr S, pcstr L, u16 V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%d", V);
    w_string(S, L, temp, comment);
}
void CInifile::w_u32(pcstr S, pcstr L, u32 V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%d", V);
    w_string(S, L, temp, comment);
}

void CInifile::w_u64(pcstr S, pcstr L, u64 V, pcstr comment)
{
    string128 temp;
#ifndef _EDITOR
    _ui64toa_s(V, temp, sizeof temp, 10);
#else
    _ui64toa(V, temp, 10);
#endif
    w_string(S, L, temp, comment);
}

void CInifile::w_s64(pcstr S, pcstr L, s64 V, pcstr comment)
{
    string128 temp;
#ifndef _EDITOR
    _i64toa_s(V, temp, sizeof temp, 10);
#else
    _i64toa(V, temp, 10);
#endif
    w_string(S, L, temp, comment);
}

void CInifile::w_s8(pcstr S, pcstr L, s8 V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%d", V);
    w_string(S, L, temp, comment);
}
void CInifile::w_s16(pcstr S, pcstr L, s16 V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%d", V);
    w_string(S, L, temp, comment);
}
void CInifile::w_s32(pcstr S, pcstr L, s32 V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%d", V);
    w_string(S, L, temp, comment);
}
void CInifile::w_float(pcstr S, pcstr L, float V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%f", V);
    w_string(S, L, temp, comment);
}
void CInifile::w_fcolor(pcstr S, pcstr L, const Fcolor& V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%f,%f,%f,%f", V.r, V.g, V.b, V.a);
    w_string(S, L, temp, comment);
}

void CInifile::w_color(pcstr S, pcstr L, u32 V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%d,%d,%d,%d", color_get_R(V), color_get_G(V), color_get_B(V), color_get_A(V));
    w_string(S, L, temp, comment);
}

void CInifile::w_ivector2(pcstr S, pcstr L, const Ivector2& V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%d,%d", V.x, V.y);
    w_string(S, L, temp, comment);
}

void CInifile::w_ivector3(pcstr S, pcstr L, const Ivector3& V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%d,%d,%d", V.x, V.y, V.z);
    w_string(S, L, temp, comment);
}

void CInifile::w_ivector4(pcstr S, pcstr L, const Ivector4& V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%d,%d,%d,%d", V.x, V.y, V.z, V.w);
    w_string(S, L, temp, comment);
}
void CInifile::w_fvector2(pcstr S, pcstr L, const Fvector2& V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%f,%f", V.x, V.y);
    w_string(S, L, temp, comment);
}

void CInifile::w_fvector3(pcstr S, pcstr L, const Fvector3& V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%f,%f,%f", V.x, V.y, V.z);
    w_string(S, L, temp, comment);
}

void CInifile::w_fvector4(pcstr S, pcstr L, const Fvector4& V, pcstr comment)
{
    string128 temp;
    xr_sprintf(temp, sizeof temp, "%f,%f,%f,%f", V.x, V.y, V.z, V.w);
    w_string(S, L, temp, comment);
}

void CInifile::w_bool(pcstr S, pcstr L, bool V, pcstr comment) { w_string(S, L, V ? "on" : "off", comment); }

void CInifile::remove_line(pcstr S, pcstr L)
{
    own_sections();
    R_ASSERT(!m_flags.test(eReadOnly));

    if (line_exist(S, L))
    {
        Sect& data = r_section(S);
        const auto item = data.LineIndex.find(L);
        R_ASSERT(item != data.LineIndex.end());
        data.Data.erase(data.Data.begin() + item->second);
        data.rebuild_index();
    }
}

void CInifile::remove_include(cpcstr include)
{
    const auto it = std::find_if(m_includes.begin(), m_includes.end(), [&](const xr_string& incl)
    {
        return xr_strcmp(incl.c_str(), include) == 0;
    });
    if (it != m_includes.end())
        m_includes.erase(it);
}

template<>
XRCORE_API pcstr CInifile::read(pcstr section, pcstr line) const
{
    return r_string(section, line);
}

template<>
XRCORE_API u8 CInifile::read(pcstr section, pcstr line) const
{
    return r_u8(section, line);
}

template<>
XRCORE_API u16 CInifile::read(pcstr section, pcstr line) const
{
    return r_u16(section, line);
}

template<>
XRCORE_API u32 CInifile::read(pcstr section, pcstr line) const
{
    return r_u32(section, line);
}

template<>
XRCORE_API s8 CInifile::read(pcstr section, pcstr line) const
{
    return r_s8(section, line);
}

template<>
XRCORE_API s16 CInifile::read(pcstr section, pcstr line) const
{
    return r_s16(section, line);
}

template<>
XRCORE_API s32 CInifile::read(pcstr section, pcstr line) const
{
    return r_s32(section, line);
}

template<>
XRCORE_API s64 CInifile::read(pcstr section, pcstr line) const
{
    return r_s64(section, line);
}

template<>
XRCORE_API float CInifile::read(pcstr section, pcstr line) const
{
    return r_float(section, line);
}

template<>
XRCORE_API Fcolor CInifile::read(pcstr section, pcstr line) const
{
    return r_fcolor(section, line);
}

template<>
XRCORE_API Ivector2 CInifile::read(pcstr section, pcstr line) const
{
    return r_ivector2(section, line);
}

template<>
XRCORE_API Ivector3 CInifile::read(pcstr section, pcstr line) const
{
    return r_ivector3(section, line);
}

template<>
XRCORE_API Ivector4 CInifile::read(pcstr section, pcstr line) const
{
    return r_ivector4(section, line);
}

template<>
XRCORE_API bool CInifile::try_read(Ivector4& outValue, pcstr section, pcstr line) const
{
    pcstr C = r_string(section, line);
    return 4 == sscanf(C, "%d,%d,%d,%d", &outValue.x, &outValue.y, &outValue.z, &outValue.w);
}

template<>
XRCORE_API Fvector2 CInifile::read(pcstr section, pcstr line) const
{
    return r_fvector2(section, line);
}

template<>
XRCORE_API bool CInifile::try_read(Fvector2& outValue, pcstr section, pcstr line) const
{
    pcstr C = r_string(section, line);
    return 2 == sscanf(C, "%f,%f", &outValue.x, &outValue.y);
}

template<>
XRCORE_API Fvector3 CInifile::read(pcstr section, pcstr line) const
{
    return r_fvector3(section, line);
}

template<>
XRCORE_API Fvector4 CInifile::read(pcstr section, pcstr line) const
{
    return r_fvector4(section, line);
}

template<>
XRCORE_API bool CInifile::read(pcstr section, pcstr line) const
{
    return r_bool(section, line);
}
