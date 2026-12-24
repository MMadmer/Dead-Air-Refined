// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// `lfs`, the file system for scripts: the functions and the answers of LuaFileSystem 1.8.0 over the engine's own names of files.
#include "pch.hpp"

#include "LuaLibraries.hpp"

#include "xrCore/Platform/File.h"
#include "xrCore/Platform/FileDetails.h"

namespace
{
namespace fs = std::filesystem;
using Details = Platform::FileDetails;

constexpr pcstr kFolder = "directory metatable";
constexpr pcstr kLock = "lock metatable";

// What a script knows an error by: the number and the words of `errno`.
int push_error(lua_State* L, const std::error_code& error)
{
    const std::error_condition said = error.default_error_condition();
    lua_pushnil(L);
    lua_pushstring(L, said.message().c_str());
    lua_pushinteger(L, said.value());
    return 3;
}

int push_result(lua_State* L, const std::error_code& error)
{
    if (error)
        return push_error(L, error);
    lua_pushboolean(L, true);
    return 1;
}

void push_text(lua_State* L, const std::string_view text) { lua_pushlstring(L, text.data(), text.size()); }

int change_folder(lua_State* L)
{
    const pcstr path = luaL_checkstring(L, 1);
    std::error_code error;
    fs::current_path(Platform::native_path(path), error);
    if (!error)
        return push_result(L, error);
    lua_pushnil(L);
    lua_pushfstring(L, "Unable to change working directory to '%s'\n%s\n", path, error.default_error_condition().message().c_str());
    return 2;
}

int current_folder(lua_State* L)
{
    push_text(L, Platform::full_path("."));
    return 1;
}

int make_folder(lua_State* L)
{
    std::error_code error;
    if (!fs::create_directory(Platform::native_path(luaL_checkstring(L, 1)), error) && !error)
        error = std::make_error_code(std::errc::file_exists);
    return push_result(L, error);
}

int remove_folder(lua_State* L)
{
    const fs::path path = Platform::native_path(luaL_checkstring(L, 1));
    std::error_code error;
    if (fs::is_directory(path, error))
        fs::remove(path, error);
    else if (!error)
        error = std::make_error_code(std::errc::not_a_directory);
    return push_result(L, error);
}

int make_link(lua_State* L)
{
    const fs::path old = Platform::native_path(luaL_checkstring(L, 1)), name = Platform::native_path(luaL_checkstring(L, 2));
    std::error_code error;
    if (!lua_toboolean(L, 3))
        fs::create_hard_link(old, name, error);
    else if (fs::is_directory(old, error))
        fs::create_directory_symlink(old, name, error);
    else
        fs::create_symlink(old, name, error);
    return push_result(L, error);
}

int touch(lua_State* L)
{
    const pcstr path = luaL_checkstring(L, 1);
    const s64 now = lua_gettop(L) == 1 ? static_cast<s64>(time(nullptr)) : 0;
    const s64 accessed = static_cast<s64>(luaL_optnumber(L, 2, static_cast<lua_Number>(now)));
    const s64 modified = static_cast<s64>(luaL_optnumber(L, 3, static_cast<lua_Number>(accessed)));
    return push_result(L, Platform::set_times(path, accessed, modified));
}

// ---- what a file is ----------------------------------------------------------------------------

pcstr mode_of(const fs::file_type type)
{
    switch (type)
    {
    case fs::file_type::regular: return "file";
    case fs::file_type::directory: return "directory";
    case fs::file_type::symlink: return "link";
    case fs::file_type::socket: return "socket";
    case fs::file_type::fifo: return "named pipe";
    case fs::file_type::character: return "char device";
    case fs::file_type::block: return "block device";
    default: return "other";
    }
}

template <auto Member>
void push_number(lua_State* L, const Details& details)
{
    lua_pushnumber(L, static_cast<lua_Number>(details.*Member));
}

struct Attribute
{
    pcstr name;
    void (*push)(lua_State*, const Details&);
};

constexpr Attribute kAttributes[]{
    {"mode", [](lua_State* L, const Details& details) { lua_pushstring(L, mode_of(details.type)); }},
    {"dev", push_number<&Details::device>},
    {"ino", push_number<&Details::inode>},
    {"nlink", push_number<&Details::links>},
    {"uid", push_number<&Details::owner>},
    {"gid", push_number<&Details::group>},
    {"rdev", push_number<&Details::special_device>},
    {"access", push_number<&Details::accessed>},
    {"modification", push_number<&Details::modified>},
    {"change", push_number<&Details::changed>},
    {"size", push_number<&Details::size>},
    {"permissions",
        [](lua_State* L, const Details& details) {
            char said[] = "rwxrwxrwx";
            for (u32 i = 0; i < 9; ++i)
                if (!(details.permissions >> (8 - i) & 1))
                    said[i] = '-';
            lua_pushstring(L, said);
        }},
};

// One attribute by its name, or all of them in the table that was given or a new one.
template <bool OfLink>
int attributes(lua_State* L)
{
    const pcstr path = luaL_checkstring(L, 1);
    const pcstr asked = lua_isstring(L, 2) ? lua_tostring(L, 2) : nullptr;
    if (OfLink && asked && !xr_strcmp(asked, "target"))
    {
        const std::string target = Platform::real_path(path);
        if (target.empty())
            return push_error(L, std::make_error_code(std::errc::no_such_file_or_directory));
        push_text(L, target);
        return 1;
    }

    const auto details = Platform::file_details(path, OfLink);
    if (!details)
    {
        push_error(L, details.error());
        lua_pushfstring(L, "cannot obtain information from file '%s': %s", path, lua_tostring(L, -2));
        lua_replace(L, -3);
        return 3;
    }
    if (asked)
    {
        for (const auto& [name, push] : kAttributes)
        {
            if (!xr_strcmp(name, asked))
            {
                push(L, *details);
                return 1;
            }
        }
        return luaL_error(L, "invalid attribute name '%s'", asked);
    }
    lua_settop(L, 2);
    if (!lua_istable(L, 2))
        lua_newtable(L);
    for (const auto& [name, push] : kAttributes)
    {
        push(L, *details);
        lua_setfield(L, -2, name);
    }
    if (const std::string target = OfLink ? Platform::real_path(path) : std::string(); !target.empty())
    {
        push_text(L, target);
        lua_setfield(L, -2, "target");
    }
    return 1;
}

// ---- the names in a folder ---------------------------------------------------------------------

struct Folder
{
    std::vector<std::string> names;
    size_t next{};
    std::error_code error;
    bool closed{};
};

Folder& folder_at(lua_State* L) { return *static_cast<Folder*>(luaL_checkudata(L, 1, kFolder)); }

int next_name(lua_State* L)
{
    Folder& folder = folder_at(L);
    luaL_argcheck(L, !folder.closed, 1, "closed directory");
    if (folder.next < folder.names.size())
    {
        push_text(L, folder.names[folder.next++]);
        return 1;
    }
    folder.closed = true;
    return folder.error ? push_error(L, folder.error) : 0;
}

int close_folder(lua_State* L)
{
    Folder& folder = folder_at(L);
    folder.closed = true;
    folder.names = {};
    return 0;
}

int forget_folder(lua_State* L)
{
    std::destroy_at(&folder_at(L));
    return 0;
}

int open_folder(lua_State* L)
{
    const pcstr path = luaL_checkstring(L, 1);
    lua_pushcfunction(L, next_name);
    Folder& folder = *std::construct_at(static_cast<Folder*>(lua_newuserdata(L, sizeof(Folder))));
    luaL_getmetatable(L, kFolder);
    lua_setmetatable(L, -2);
    // (A folder that is not there is said by the first step, as it always was here.)
    if (fs::is_directory(Platform::native_path(path), folder.error))
    {
        folder.names = {".", ".."};
        for (Platform::FolderEntry& entry : Platform::folder_entries(path))
            folder.names.push_back(std::move(entry.name));
    }
    else if (!folder.error)
        folder.error = std::make_error_code(std::errc::no_such_file_or_directory);
    return 2;
}

// ---- open files and locks ----------------------------------------------------------------------

std::FILE* file_at(lua_State* L, const pcstr function)
{
    std::FILE* const file = *static_cast<std::FILE**>(luaL_checkudata(L, 1, LUA_FILEHANDLE));
    if (!file)
        luaL_error(L, "%s: closed file", function);
    return file;
}

int push_locked(lua_State* L, std::FILE* file, const Platform::PartLock lock, const int begin)
{
    return push_result(L, Platform::lock_part(
        file, lock, static_cast<s64>(luaL_optnumber(L, begin, 0)), static_cast<s64>(luaL_optnumber(L, begin + 1, 0))));
}

int lock_file(lua_State* L)
{
    std::FILE* const file = file_at(L, "lock");
    switch (*luaL_checkstring(L, 2))
    {
    case 'r': return push_locked(L, file, Platform::PartLock::Shared, 3);
    case 'w': return push_locked(L, file, Platform::PartLock::Alone, 3);
    case 'u': return push_locked(L, file, Platform::PartLock::None, 3);
    }
    return luaL_error(L, "lock: invalid mode");
}

int unlock_file(lua_State* L) { return push_locked(L, file_at(L, "unlock"), Platform::PartLock::None, 2); }

int set_mode(lua_State* L)
{
    static constexpr pcstr kModes[]{"binary", "text", nullptr};
    std::FILE* const file = file_at(L, "setmode");
    const auto before = Platform::set_text_mode(file, luaL_checkoption(L, 2, nullptr, kModes) == 1);
    if (!before)
        return push_error(L, before.error());
    lua_pushboolean(L, true);
    lua_pushstring(L, kModes[*before]);
    return 2;
}

struct FolderLock
{
    std::FILE* file;
    std::string path;
};

int lock_folder(lua_State* L)
{
    const std::string path = std::string(luaL_checkstring(L, 1)) + "/lockfile.lfs";
    const auto file = Platform::open_alone(path.c_str());
    if (!file)
    {
        lua_pushnil(L);
        lua_pushstring(L, "File exists");
        return 2;
    }
    std::construct_at(static_cast<FolderLock*>(lua_newuserdata(L, sizeof(FolderLock))), *file, path);
    luaL_getmetatable(L, kLock);
    lua_setmetatable(L, -2);
    return 1;
}

FolderLock& lock_at(lua_State* L) { return *static_cast<FolderLock*>(luaL_checkudata(L, 1, kLock)); }

int unlock_folder(lua_State* L)
{
    FolderLock& lock = lock_at(L);
    if (std::FILE* const file = std::exchange(lock.file, nullptr))
    {
        std::fclose(file);
        Platform::remove_file(lock.path.c_str());
    }
    return 0;
}

int forget_lock(lua_State* L)
{
    unlock_folder(L);
    std::destroy_at(&lock_at(L));
    return 0;
}

void set_functions(lua_State* L, const std::initializer_list<luaL_Reg> functions)
{
    for (const auto& [name, function] : functions)
    {
        lua_pushcfunction(L, function);
        lua_setfield(L, -2, name);
    }
}

void make_type(lua_State* L, const pcstr name, const std::initializer_list<luaL_Reg> methods, const lua_CFunction forget)
{
    luaL_newmetatable(L, name);
    lua_newtable(L);
    set_functions(L, methods);
    lua_setfield(L, -2, "__index");
    set_functions(L, {{"__gc", forget}});
    lua_pop(L, 1);
}
} // namespace

void open_script_files(lua_State* L)
{
    make_type(L, kFolder, {{"next", next_name}, {"close", close_folder}}, forget_folder);
    make_type(L, kLock, {{"free", unlock_folder}}, forget_lock);

    constexpr luaL_Reg kFunctions[]{
        {"attributes", attributes<false>},
        {"chdir", change_folder},
        {"currentdir", current_folder},
        {"dir", open_folder},
        {"link", make_link},
        {"lock", lock_file},
        {"lock_dir", lock_folder},
        {"mkdir", make_folder},
        {"rmdir", remove_folder},
        {"setmode", set_mode},
        {"symlinkattributes", attributes<true>},
        {"touch", touch},
        {"unlock", unlock_file},
        {nullptr, nullptr},
    };
    luaL_register(L, "lfs", kFunctions);
    lua_pushliteral(L, "LuaFileSystem is a Lua library developed to complement the set of functions related to file systems offered by the "
                       "standard Lua distribution");
    lua_setfield(L, -2, "_DESCRIPTION");
    lua_pushliteral(L, "LuaFileSystem 1.8.0");
    lua_setfield(L, -2, "_VERSION");
    lua_pop(L, 1);
}
