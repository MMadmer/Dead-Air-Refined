// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Everything the engine gives to scripts, by the names and the kinds of values Lua sees: a script written for any earlier
// version calls these. What a C++ type is called and how a value reaches the engine is no part of it.
#include "xrGame/StdAfx.h"

#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrScriptEngine/script_engine.hpp"
#include "xrServerEntities/object_factory.h"

#include "check.h"

#include <format>
#include <map>
#include <set>

#ifndef _MSC_VER
#include <cxxabi.h>
#endif

namespace
{
using namespace luabind::detail;

#ifdef _MSC_VER
std::string name_of(const std::type_info& type) { return type.name(); }
bool is_enum(const std::type_info& type) { return name_of(type).starts_with("enum "); }
#else
std::string name_of(const std::type_info& type)
{
    char* const plain = abi::__cxa_demangle(type.name(), nullptr, nullptr, nullptr);
    const std::string name = plain ? plain : type.name();
    std::free(plain);
    return name;
}
bool is_enum(const std::type_info& type) { return dynamic_cast<const abi::__enum_type_info*>(&type); }
#endif

class BindingsList
{
    lua_State* L;
    std::map<std::string, std::string> m_lines;
    std::set<const void*> m_seen;

    std::string class_name(const std::type_info& type) const
    {
        const class_rep* c = class_registry::get_registry(L)->find_class(type);
        return c ? c->name() : "object";
    }

    // The kind of value a script passes or gets; empty for what Lua does not see.
    std::string kind(const type_text& text) const
    {
        const std::string name = text.name ? text.name : name_of(*text.type);
        const auto has = [&](std::string_view part) { return name.find(part) != name.npos; };
        for (unsigned left = text.decorations; left; left >>= 4)
        {
            if ((left & 15) == type_text::function)
                return "function";
        }
        if (name == "lua_State")
            return {};
        if (name == "void")
            return "nil";
        if (name == "bool" || name == "table")
            return name;
        if ((name == "char" && text.decorations) || has("shared_str") || has("basic_string") || name == "luabind::string")
            return "string";
        if (text.name)
            return name == "luabind::object" || name == "luabind::argument" ? "any" : "number";
        if (is_enum(*text.type) || name == "float" || name == "double" || name.ends_with("char") || name.ends_with("__int64") || name.ends_with("long"))
            return "number";
        return class_name(*text.type);
    }

    static const function_object* function_at(lua_State* L, int index)
    {
        const function_object* result = nullptr;
        if (is_luabind_function(L, index) && lua_getupvalue(L, index, 1))
        {
            result = *static_cast<function_object**>(lua_touserdata(L, -1));
            lua_pop(L, 1);
        }
        return result;
    }

    // Every overload as "result(arguments)"; `self` leaves the object of a method out.
    std::string overloads(const function_object* f, bool self) const
    {
        std::multiset<std::string> all;
        for (; f; f = f->next)
        {
            std::string arguments;
            bool first = self;
            for (int i = 1; i < f->signature_size; ++i)
            {
                const std::string one = kind(*f->signature[i]);
                if (one.empty())
                    continue;
                if (!std::exchange(first, false))
                    arguments += (arguments.empty() ? "" : ", ") + one;
            }
            const std::string result = kind(*f->signature[0]);
            all.insert((result == "nil" ? "" : result) + "(" + arguments + ")");
        }
        std::string text;
        for (const std::string& one : all)
            text += (text.empty() ? "" : " | ") + one;
        return text;
    }

    // What is on the top of the stack, as the member `name`.
    void add_value(const std::string& name, bool self)
    {
        if (const function_object* f = function_at(L, lua_gettop(L)))
            m_lines[name] = overloads(f, self);
        else if (lua_tocfunction(L, -1) == &property_tag)
        {
            lua_getupvalue(L, -1, 1);
            const function_object* get = function_at(L, lua_gettop(L));
            lua_pop(L, 1);
            lua_getupvalue(L, -1, 2);
            const bool writable = !lua_isnil(L, -1);
            lua_pop(L, 1);
            m_lines[name] = std::format("{}{}", writable ? "" : "readonly ", get ? kind(*get->signature[0]) : "any");
        }
        else if (lua_isuserdata(L, -1) && is_class_rep(L, lua_gettop(L)))
        {
            const std::string own = static_cast<class_rep*>(lua_touserdata(L, -1))->name();
            m_lines[name] = own == name ? "class" : "class " + own;
        }
        else if (lua_istable(L, -1))
            add_namespace(name + ".");
        else
            m_lines[name] = lua_typename(L, lua_type(L, -1));
    }

    static bool inherited(lua_State* L, const class_rep& c)
    {
        // The name and the value are on the top: does a base have the same one?
        for (const auto& base : c.bases())
        {
            base.base->get_table(L);
            lua_pushvalue(L, -3);
            lua_rawget(L, -2);
            const bool same = lua_rawequal(L, -1, -3);
            lua_pop(L, 2);
            if (same || inherited(L, *base.base))
                return true;
        }
        return false;
    }

    void add_class(const class_rep& c)
    {
        const std::string name = c.name();
        std::string bases;
        for (const auto& base : c.bases())
            bases += (bases.empty() ? "" : ", ") + std::string(base.base->name());
        // (A class that has no name of its own among the globals is one of a namespace or only comes from a function.)
        std::string& line = m_lines[name];
        line = (line == "class" ? line : "class of values") + (bases.empty() ? "" : " : " + bases);
        // (The values of `clsid` are places in a sorted list and move with every new class: scripts read them by name.)
        for (const auto& [constant, value] : c.static_constants())
            m_lines[name + "." + constant] = name == "clsid" ? "number" : std::format("= {}", value);
        c.get_table(L);
        for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1))
        {
            if (lua_type(L, -2) == LUA_TSTRING && !inherited(L, c))
                add_value(name + "." + lua_tostring(L, -2), true);
        }
        lua_pop(L, 1);
    }

    void add_namespace(const std::string& prefix)
    {
        if (!m_seen.insert(lua_topointer(L, -1)).second)
            return;
        for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1))
        {
            if (lua_type(L, -2) == LUA_TSTRING && strcmp(lua_tostring(L, -2), "package"))
                add_value(prefix + lua_tostring(L, -2), false);
        }
    }

public:
    explicit BindingsList(lua_State* state) : L(state)
    {
        lua_pushvalue(L, LUA_GLOBALSINDEX);
        add_namespace("");
        lua_pop(L, 1);
        for (const auto& [type, c] : class_registry::get_registry(L)->get_classes())
        {
            if (*c->name())
                add_class(*c);
        }
    }

    std::string text() const
    {
        std::string all;
        for (const auto& [name, value] : m_lines)
            all += name + '\t' + value + '\n';
        return all;
    }
};

struct Factory : CObjectFactory
{
    static const OBJECT_ITEM_STORAGE& items() { return (object_factory().*&Factory::clsids)(); }
};

// The scripts' side of the engine over an empty game: no settings, no script file, no classes a script registers.
void start_scripts()
{
    static const bool started = [] {
        tests::start_file_system();
        tests::set_settings("[story_ids]\n[spawn_story_ids]\n");
        g_object_factory = xr_new<CObjectFactory>();
        GEnv.ScriptEngine = xr_new<CScriptEngine>();
        GEnv.ScriptEngine->init(xray::script_export::node::export_all, true);
        object_factory().register_script();
        return true;
    }();
    (void)started;
}
} // namespace

TEST(bindings, class_ids)
{
    start_scripts();
    std::string out;
    std::map<std::string, std::string> lines;
    for (const CObjectItemAbstract* item : Factory::items())
    {
        string16 id;
        CLSID2TEXT(item->clsid(), id);
        lines[id] = item->script_clsid().c_str();
    }
    for (const auto& [id, name] : lines)
        out += std::format("{}\t{}\n", id, name);
    tests::golden_list("bindings/class_ids.txt", out);
}

TEST(bindings, everything_scripts_are_given)
{
    start_scripts();
    tests::golden_list("bindings/scripts.txt", BindingsList(GEnv.ScriptEngine->lua()).text());
}
