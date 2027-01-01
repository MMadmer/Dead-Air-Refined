#include "pch_script.h"

#include <luabind/copy_policy.hpp>

#include "xrCore/LocatorAPI.h"
#include "xrXms/xms_catalog.h"
#include "xrScriptEngine/script_protect.hpp"

#include "base/alife_space.h"
#include "alife/alife_storage_manager.h"
#include "script/base_client_classes_wrappers.h"
#include "alife/save_catalog.h"
#include "alife/save_files.h"
#include "xrCore/Platform/System.h"
#include "xrCore/Tuning.h"
#include "xrScriptEngine/script_method.hpp"

LPCSTR get_file_age_str(CLocatorAPI* fs, LPCSTR nm);
CLocatorAPI* getFS() { return &FS; }
LPCSTR update_path_script(CLocatorAPI* fs, LPCSTR initial, LPCSTR src)
{
    string_path temp;
    shared_str temp_2;
    fs->update_path(temp, initial, src);
    temp_2 = temp;
    return temp_2.c_str();
}

//Alundaio: Set flag to rescan all files in path
void rescan_path_script(CLocatorAPI* fs, pcstr initial)
{
    // The alias comes from a script, so it can simply be wrong. The single-argument
    // get_path asserts and then returns *end() anyway - and this used to write
    // through that dead iterator the moment the assert was ignored. The bool
    // overload answers the same lookup without pretending it cannot fail.
    FS_Path* path = nullptr;
    if (fs->get_path(initial, &path) && path)
        path->m_Flags.set(FS_Path::flNeedRescan, true);
    else
        Msg("! [fs] rescan_path: unknown path alias [%s]", initial ? initial : "");
}
//-Alundaio

class FS_file_list
{
    xr_vector<pstr>* m_p;

public:
    FS_file_list(xr_vector<pstr>* p) : m_p(p) {}
    // file_list_open answers a null vector for a folder that does not exist, and
    // this wrapper is returned by value - so Lua gets a live object holding that
    // null and faults on the first call. A missing folder is an ordinary answer
    // for a script scanning an optional directory, so it reads as empty. Out of
    // range answers "" for the same reason: at() would throw across the Lua
    // boundary, and neither fault is something a script can pcall its way out of.
    u32 Size() { return m_p ? u32(m_p->size()) : 0; }
    LPCSTR GetAt(u32 idx) { return (m_p && idx < m_p->size()) ? m_p->at(idx) : ""; }
    void Free()
    {
        if (m_p)
        {
            FS.file_list_close(m_p);
            m_p = nullptr;
        }
    };
};

// "Thu Dec 24 21:05:00 2026" and the end of a line, as asctime writes it.
template <size_t Size>
void write_time(char (&text)[Size], const std::time_t time)
{
    const std::tm local = Platform::local_time(time);
    std::strftime(text, Size, "%a %b %d %H:%M:%S %Y\n", &local);
}

struct FS_item
{
    string_path name;
    u32 size;
    u32 modif;
    string256 buff;

    LPCSTR NameShort() { return name; }
    LPCSTR NameFull() { return name; }
    u32 Size() { return size; }
    LPCSTR Modif()
    {
        write_time(buff, modif);
        return buff;
    }

    LPCSTR ModifDigitOnly()
    {
        const std::tm time = Platform::local_time(modif);
        xr_sprintf(buff, "%02d/%02d/%4d %02d:%02d", time.tm_mday, time.tm_mon + 1, time.tm_year + 1900, time.tm_hour,
            time.tm_min);
        return buff;
    }
};

template <bool b>
bool sizeSorter(const FS_item& itm1, const FS_item& itm2)
{
    if constexpr (b)
        return (itm1.size < itm2.size);
    return (itm2.size < itm1.size);
}
template <bool b>
bool modifSorter(const FS_item& itm1, const FS_item& itm2)
{
    if constexpr (b)
        return (itm1.modif < itm2.modif);
    return (itm2.modif < itm1.modif);
}
template <bool b>
bool nameSorter(const FS_item& itm1, const FS_item& itm2)
{
    if constexpr (b)
        return (xr_strcmp(itm1.name, itm2.name) < 0);
    return (xr_strcmp(itm2.name, itm1.name) < 0);
}

class FS_file_list_ex
{
    xr_vector<FS_item> m_file_items;

public:
    enum
    {
        eSortByNameUp = 0,
        eSortByNameDown,
        eSortBySizeUp,
        eSortBySizeDown,
        eSortByModifUp,
        eSortByModifDown
    };
    FS_file_list_ex(LPCSTR path, u32 flags, LPCSTR mask);

    u32 Size() { return u32(m_file_items.size()); }
    // Answers nil out of range instead of copying an FS_item from past the end of the vector.
    // Dead Air's own main menu reads GetAt(0) before testing it, which faulted with no saves.
    FS_item* GetAt(u32 idx) { return idx < m_file_items.size() ? &m_file_items[idx] : nullptr; }
    void Sort(u32 flags);
};

static bool fs_allowed(pcstr what, const xr_string& path, XMS::Protect::Access access);

namespace
{
// configs\engine\saves.ltx
struct SavesList
{
    u32 read_ahead;
    void Read(const Tuning::Section& in) { in(read_ahead, "read_ahead"); }
};
const Tuning::Table<SavesList> g_saves_list{"engine_saves_list"};
} // namespace

// Who lists the saves shows them, and asks what is in the one that is looked at: the newest are read ahead.
static void expect_lines_of(const xr_vector<FS_item>& files)
{
    xr_vector<const FS_item*> newest;
    for (const FS_item& file : files)
        if (std::string_view(file.name).ends_with(SAVE_EXTENSION))
            newest.push_back(&file);
    const auto page = newest.begin() + std::min<size_t>(g_saves_list->read_ahead, newest.size());
    std::partial_sort(newest.begin(), page, newest.end(),
        [](const FS_item* a, const FS_item* b) { return a->modif > b->modif; });
    for (auto file = newest.begin(); file != page; ++file)
        SaveCatalog::expect(std::string_view((*file)->name).substr(0, xr_strlen((*file)->name) - xr_strlen(SAVE_EXTENSION)));
}

FS_file_list_ex::FS_file_list_ex(LPCSTR path, u32 flags, LPCSTR mask)
{
    FS_Path* rootPath{};
    // Absolute paths are used by the shipped debug editors.
    const bool alias = FS.get_path(path, &rootPath);
    // a folder named by its path is listed wherever it is: in protected mode only where a script may read
    if (!alias && XMS::Catalog::ProtectedMode() && !fs_allowed("file_list_open_ex", path ? path : "", XMS::Protect::Access::Read))
        return;
    const bool saves = !xr_strcmp(path, "$game_saves$");
    {
        // While a save is given its names the list is the one of a moment ago, which has it as it was.
        const SaveFiles::Still still(std::try_to_lock);
        if (!saves || still)
        {
            if (alias)
                rootPath->m_Flags.set(FS_Path::flNeedRescan, TRUE);
            FS.rescan_pathes();
        }
    }

    FS_FileSet files;
    FS.file_list(files, path, flags, mask);

    for (auto it = files.begin(); it != files.end(); ++it)
    {
        m_file_items.push_back(FS_item());
        FS_item& itm = m_file_items.back();
        memset(itm.name, 0, sizeof(itm.name));
        xr_strcat(itm.name, it->name.c_str());
        itm.modif = (u32)it->time_write;
        itm.size = it->size;
    }
    if (saves)
        expect_lines_of(m_file_items);
}

void FS_file_list_ex::Sort(u32 flags)
{
    if (flags == eSortByNameUp)
        std::sort(m_file_items.begin(), m_file_items.end(), nameSorter<true>);
    else if (flags == eSortByNameDown)
        std::sort(m_file_items.begin(), m_file_items.end(), nameSorter<false>);
    else if (flags == eSortBySizeUp)
        std::sort(m_file_items.begin(), m_file_items.end(), sizeSorter<true>);
    else if (flags == eSortBySizeDown)
        std::sort(m_file_items.begin(), m_file_items.end(), sizeSorter<false>);
    else if (flags == eSortByModifUp)
        std::sort(m_file_items.begin(), m_file_items.end(), modifSorter<true>);
    else if (flags == eSortByModifDown)
        std::sort(m_file_items.begin(), m_file_items.end(), modifSorter<false>);
}

FS_file_list_ex file_list_open_ex(CLocatorAPI* fs, LPCSTR path, u32 flags, LPCSTR mask)
{
    return FS_file_list_ex(path, flags, mask);
}

FS_file_list file_list_open_script(CLocatorAPI* fs, LPCSTR initial, u32 flags)
{
    return FS_file_list(fs->file_list_open(initial, flags));
}

FS_file_list file_list_open_script_2(CLocatorAPI* fs, LPCSTR initial, LPCSTR folder, u32 flags)
{
    return FS_file_list(fs->file_list_open(initial, folder, flags));
}

// ---- protected mode (docs/dead-air/MOD_CATALOG.md 9.2) ----------------------------------------

// The physical path a call with an optional alias names - the way CLocatorAPI resolves it.
static xr_string fs_physical(CLocatorAPI* fs, LPCSTR alias, LPCSTR name)
{
    string_path full{};
    if (alias && alias[0])
        fs->update_path(full, alias, name);
    else
        xr_strcpy(full, name ? name : "");
    return full;
}

static bool fs_allowed(pcstr what, const xr_string& path, XMS::Protect::Access access)
{
    xr_string why;
    if (XMS::Protect::Allow(path.c_str(), access, why))
        return true;
    string512 subject{};
    xr_sprintf(subject, "getFS():%s(\"%s\")", what, path.c_str());
    ScriptProtect::Refused(GEnv.ScriptEngine ? GEnv.ScriptEngine->lua() : nullptr, subject, why.c_str());
    return false;
}

static bool lies_in_saves(const std::string& path)
{
    const std::string saves = Platform::full_path(FS.get_path("$game_saves$")->m_Path);
    return !xr_strnicmp(saves.c_str(), path.c_str(), saves.size());
}

// A save that is being written gives its files their names behind the game: they would come back after a script that
// deletes or renames them, and a copy would be of the last save. So it ends before a script touches what lies there, or a
// folder that holds it.
static void finish_saves_at(const xr_string& path)
{
    const std::string saves = Platform::full_path(FS.get_path("$game_saves$")->m_Path);
    const std::string touched = Platform::full_path(path.c_str());
    if (!xr_strnicmp(saves.c_str(), touched.c_str(), std::min(saves.size(), touched.size())))
        CALifeStorageManager::wait_for_pending_saves();
}

static void file_delete_script(CLocatorAPI* fs, const xr_string& path)
{
    if (!fs_allowed("file_delete", path, XMS::Protect::Access::Write))
        return;
    finish_saves_at(path);
    // The world of a save is the save: nobody has a use for what is left of its name.
    const std::string file = Platform::full_path(path.c_str());
    if (!(file.ends_with(SAVE_EXTENSION) || file.ends_with(SAVE_EXTENSION_LEGACY)) || !lies_in_saves(file))
        return fs->file_delete(path.c_str());
    if (const std::error_code error = SaveFiles::remove(SaveFiles::Names(file)))
        Msg("! The save '%s' is not deleted whole (system error %d)", file.c_str(), error.value());
    fs->get_path("$game_saves$")->m_Flags.set(FS_Path::flNeedRescan, TRUE);
    fs->rescan_pathes();
}

static void dir_delete_script(CLocatorAPI* fs, const xr_string& path, int remove_files)
{
    using XMS::Protect::Access;
    const bool folder = path.ends_with(_DELIMITER);
    if (!fs_allowed("dir_delete", path, folder ? Access::WriteDir : Access::Write))
        return;
    // A file goes with its folder where it may go by itself.
    if (folder && remove_files && XMS::Catalog::ProtectedMode())
    {
        FS_FileSet files;
        fs->file_list(files, path.c_str(), FS_ListFiles);
        for (const FS_File& file : files)
            if (!fs_allowed("dir_delete", path + file.name, Access::Write))
                return;
    }
    finish_saves_at(path);
    fs->dir_delete(path.c_str(), remove_files);
}

// exist() with a type that asks the disk: a file the game lists answers without it, any other
// path is a read - of a network path too, which would hand the player's credentials to its server.
static FileStatus exist_on_disk(CLocatorAPI* fs, const xr_string& path, FSType type)
{
    if (XMS::Catalog::ProtectedMode() && type != FSType::Virtual && !fs->GetFileDesc(path.c_str()) &&
        !fs_allowed("exist", path, XMS::Protect::Access::Read))
        return FileStatus(false, true);
    return fs->exist(path.c_str(), type);
}

LPCSTR get_file_age_str(CLocatorAPI* fs, LPCSTR nm)
{
    static thread_local string64 text;
    write_time(text, fs->get_file_age(nm));
    return text;
}

void fs_registrator::script_register(lua_State* luaState)
{
    using namespace luabind;
    using namespace luabind::policy;

    module(luaState)
    [
        class_<FS_item>("FS_item")
            .def("NameFull", &FS_item::NameFull)
            .def("NameShort", &FS_item::NameShort)
            .def("Size", &FS_item::Size)
            .def("ModifDigitOnly", &FS_item::ModifDigitOnly)
            .def("Modif", &FS_item::Modif),

        class_<FS_file_list_ex>("FS_file_list_ex")
            .def("Size", &FS_file_list_ex::Size)
            // copy<0> keeps the old by-value contract: scripts still get their own FS_item,
            // not a pointer into a list that may outlive them.
            .def("GetAt", &FS_file_list_ex::GetAt, copy<0>())
            .def("Sort", &FS_file_list_ex::Sort),

        class_<FS_file_list>("FS_file_list")
            .def("Size", &FS_file_list::Size)
            .def("GetAt", &FS_file_list::GetAt)
            .def("Free", &FS_file_list::Free),

        class_<FS_Path>("FS_Path")
            .def_readonly("m_Path", &FS_Path::m_Path)
            .def_readonly("m_Root", &FS_Path::m_Root)
            .def_readonly("m_Add", &FS_Path::m_Add)
            .def_readonly("m_DefExt", &FS_Path::m_DefExt)
            .def_readonly("m_FilterCaption", &FS_Path::m_FilterCaption),

        class_<CLocatorAPI::file>("fs_file")
            .def_readonly("name", &CLocatorAPI::file::name)
            .def_readonly("vfs", &CLocatorAPI::file::vfs)
            .def_readonly("ptr", &CLocatorAPI::file::ptr)
            .def_readonly("size_real", &CLocatorAPI::file::size_real)
            .def_readonly("size_compressed", &CLocatorAPI::file::size_compressed)
            .def_readonly("modif", &CLocatorAPI::file::modif),

        class_<FileStatus>("FileStatus")
            .def_readonly("Exists", &FileStatus::Exists)
            .def_readonly("External", &FileStatus::External),

        class_<CLocatorAPI>("FS")
            .enum_("FS_sort_mode")
            [
                value("FS_sort_by_name_up", int(FS_file_list_ex::eSortByNameUp)),
                value("FS_sort_by_name_down", int(FS_file_list_ex::eSortByNameDown)),
                value("FS_sort_by_size_up", int(FS_file_list_ex::eSortBySizeUp)),
                value("FS_sort_by_size_down", int(FS_file_list_ex::eSortBySizeDown)),
                value("FS_sort_by_modif_up", int(FS_file_list_ex::eSortByModifUp)),
                value("FS_sort_by_modif_down", int(FS_file_list_ex::eSortByModifDown))
            ]
            .enum_("FS_List")
            [
                value("FS_ListFiles", int(FS_ListFiles)),
                value("FS_ListFolders", int(FS_ListFolders)),
                value("FS_ClampExt", int(FS_ClampExt)),
                value("FS_RootOnly", int(FS_RootOnly)),
                value("FS_FullName", int(FS_FullName))
            ]
            .enum_("FSType")
            [
                value("FSType_Virtual", int(FSType::Virtual)),
                value("FSType_External", int(FSType::External)),
                value("FSType_Any", int(FSType::Any))
            ]
            .def("path_exist", &CLocatorAPI::path_exist)
            .def("update_path", &update_path_script)
            .def("get_path", static_cast<FS_Path*(CLocatorAPI::*)(pcstr)>(&CLocatorAPI::get_path))
            .def("get_path", static_cast<bool(CLocatorAPI::*)(pcstr, FS_Path**)>(&CLocatorAPI::get_path))
            .def("append_path", +[](CLocatorAPI* fs, pcstr alias, pcstr root, pcstr add, bool recursive) -> FS_Path*
            {
                // a new root reads files from wherever it points: only where a script may read
                if (XMS::Catalog::ProtectedMode() &&
                    !fs_allowed("append_path", fs_physical(fs, root, add), XMS::Protect::Access::Read))
                    return nullptr;
                return fs->append_path(alias, root, add, recursive);
            })
            .def("rescan_path", &rescan_path_script) //Alundaio

            .def("file_delete", +[](CLocatorAPI* fs, LPCSTR path, LPCSTR nm)
            {
                file_delete_script(fs, fs_physical(fs, path, nm));
            })
            .def("file_delete", +[](CLocatorAPI* fs, LPCSTR full_path)
            {
                file_delete_script(fs, fs_physical(fs, nullptr, full_path));
            })

            .def("dir_delete", +[](CLocatorAPI* fs, LPCSTR full_path, int remove_files)
            {
                dir_delete_script(fs, fs_physical(fs, nullptr, full_path), remove_files);
            })
            .def("dir_delete", +[](CLocatorAPI* fs, LPCSTR path, LPCSTR nm, int remove_files)
            {
                dir_delete_script(fs, fs_physical(fs, path, nm), remove_files);
            })

            .def("file_rename", +[](CLocatorAPI* fs, LPCSTR src, LPCSTR dest, bool overwrite)
            {
                const xr_string from = fs_physical(fs, nullptr, src), to = fs_physical(fs, nullptr, dest);
                if (!fs_allowed("file_rename", from, XMS::Protect::Access::Write) ||
                    !fs_allowed("file_rename", to, XMS::Protect::Access::Write))
                    return;
                finish_saves_at(from);
                finish_saves_at(to);
                fs->file_rename(from.c_str(), to.c_str(), overwrite);
            })
            .def("file_length", +[](CLocatorAPI* fs, LPCSTR path) -> int
            {
                // a file the game does not list is asked of the disk: a read of it
                if (XMS::Catalog::ProtectedMode() && path && !fs->GetFileDesc(path) &&
                    !fs_allowed("file_length", path, XMS::Protect::Access::Read))
                    return -1;
                return fs->file_length(path);
            })
            // Of a text of the game from the first place of `from` on, with no regard to its spaces and lines: whether
            // it is the one that is known. 0: there is no such file or no such place in it.
            .def("file_checksum", +[](CLocatorAPI* fs, LPCSTR path, LPCSTR nm, LPCSTR from) -> u32
            {
                string_path full;
                IReader* file = fs->exist(full, path, nm) ? fs->r_open(full) : nullptr;
                if (!file)
                    return 0;
                const std::string_view text{ static_cast<pcstr>(file->pointer()), size_t(file->length()) };
                xr_string kept;
                if (const size_t at = text.find(from); at != std::string_view::npos)
                    std::ranges::copy_if(text.substr(at), std::back_inserter(kept), [](char c) { return u8(c) > ' '; });
                fs->r_close(file);
                return kept.empty() ? 0 : crc32(kept.data(), u32(kept.size()));
            })
            .def("file_copy", +[](CLocatorAPI* fs, LPCSTR src, LPCSTR dest)
            {
                const xr_string from = fs_physical(fs, nullptr, src), to = fs_physical(fs, nullptr, dest);
                if (!fs_allowed("file_copy", from, XMS::Protect::Access::Read) ||
                    !fs_allowed("file_copy", to, XMS::Protect::Access::Write))
                    return;
                finish_saves_at(from);
                finish_saves_at(to);
                fs->file_copy(from.c_str(), to.c_str());
            })

            .def("exist", &CLocatorAPI::GetFileDesc)
            .def("exist", +[](CLocatorAPI* fs, pcstr path, pcstr name)
            {
                string_path temp;
                fs->update_path(temp, path, name);
                return fs->GetFileDesc(temp);
            })
            .def("exist", +[](CLocatorAPI* fs, LPCSTR name, FSType type)
            {
                return exist_on_disk(fs, name ? name : "", type);
            })
            .def("exist", +[](CLocatorAPI* fs, LPCSTR path, LPCSTR name, FSType type)
            {
                return exist_on_disk(fs, fs_physical(fs, path, name), type);
            })

            .def("get_file_age", &CLocatorAPI::get_file_age)
            .def("get_file_age_str", &get_file_age_str)
            .def("r_open", +[](CLocatorAPI* fs, LPCSTR path, LPCSTR nm) -> IReader*
            {
                if (XMS::Catalog::ProtectedMode() &&
                    !fs_allowed("r_open", fs_physical(fs, path, nm), XMS::Protect::Access::Read))
                    return nullptr;
                return fs->r_open(path, nm);
            })
            .def("r_open", +[](CLocatorAPI* fs, LPCSTR nm) -> IReader*
            {
                if (XMS::Catalog::ProtectedMode() && !fs_allowed("r_open", nm, XMS::Protect::Access::Read))
                    return nullptr;
                return fs->r_open(nm);
            })
            .def("r_close", (void (CLocatorAPI::*)(IReader*&))(&CLocatorAPI::r_close))

            .def("w_open", +[](CLocatorAPI* fs, LPCSTR path, LPCSTR nm) -> IWriter*
            {
                if (!fs_allowed("w_open", fs_physical(fs, path, nm), XMS::Protect::Access::Write))
                    return nullptr;
                return fs->w_open(path, nm);
            })
            .def("w_open", +[](CLocatorAPI* fs, LPCSTR nm) -> IWriter*
            {
                if (!fs_allowed("w_open", nm, XMS::Protect::Access::Write))
                    return nullptr;
                return fs->w_open(nm);
            })
            .def("w_close", &CLocatorAPI::w_close)

            .def("file_list_open", &file_list_open_script)
            .def("file_list_open", &file_list_open_script_2)
            .def("file_list_open_ex", &file_list_open_ex),

        def("getFS", getFS)
    ];
}
