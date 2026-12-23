// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch.hpp"
#include "script_method.hpp"

#include "xrCommon/xr_unordered_map.h"

// The virtual machine is built without GC64 (docs/dead-air/DEPENDENCIES.md); its headers have to agree.
#ifndef LUAJIT_DISABLE_GC64
#define LUAJIT_DISABLE_GC64
#endif
#include <lj_bc.h>
#include <lj_obj.h>

#include <luabind/detail/class_registry.hpp>
#include <luabind/detail/class_rep.hpp>
#include <luabind/detail/object_rep.hpp>
#include <luabind/wrapper_base.hpp>

using luabind::detail::class_registry;
using luabind::detail::class_rep;
using luabind::detail::object_rep;

namespace
{
// What luabind keeps of a class. The tables stay the same for the life of the class, what they hold does not.
struct ScriptClass
{
    // The functions the class's calls end in: its own by a script, else the C++ class's.
    const GCtab* functions{};
    // The C++ class under it: its members as C++ calls them, and the functions they end in by default.
    const class_rep* native{};
    const GCtab* native_members{};
    const GCtab* native_functions{};
    const std::type_info* type{};
};

struct Machine
{
    u32 number{};
    const GCstr* index{}; // "__index"
    const GCtab* class_metatables[2]{};
    xr_unordered_map<const class_rep*, ScriptClass> classes;
    // The C++ classes a script has written into.
    xr_vector<const class_rep*> changed;
} machine;

// A string of the virtual machine that stays where it is.
const GCstr* pin(lua_State* L, pcstr text)
{
    lua_pushstring(L, text);
    const GCstr* string = strV(L->top - 1);
    luaL_ref(L, LUA_REGISTRYINDEX);
    return string;
}

// The table on top of the stack, taken off it. Something else keeps it alive.
const GCtab* pop_table(lua_State* L)
{
    const GCtab* table = lua_istable(L, -1) ? tabV(L->top - 1) : nullptr;
    lua_pop(L, 1);
    return table;
}

const TValue* find(const GCtab* table, const GCstr* key)
{
    if (!table)
        return nullptr;
    for (const Node* node = &noderef(table->node)[key->sid & table->hmask]; node; node = nextnode(node))
    {
        if (tvisstr(&node->key) && strV(&node->key) == key)
            return tvisnil(&node->val) ? nullptr : &node->val;
    }
    return nullptr;
}

bool same_function(const TValue* a, const TValue* b)
{
    return a && b && tvisfunc(a) && tvisfunc(b) && funcV(a) == funcV(b);
}

// A member of an object as luabind finds it: in the object's own table, then in its class's.
const TValue* find_member(const GCudata* object, const GCstr* key)
{
    const GCtab* table = tabref(object->env);
    const TValue* value = find(table, key);
    return value || !table ? value : find(tabref(table->metatable), key);
}

// A global as a script's function finds it: in its file's table, then along the tables behind it.
const TValue* find_global(const GCtab* environment, const GCstr* name)
{
    for (u32 depth = 0; environment && depth < 8; ++depth)
    {
        if (const TValue* value = find(environment, name))
            return value;
        const TValue* index = find(tabref(environment->metatable), machine.index);
        environment = index && tvistab(index) ? tabV(index) : nullptr;
    }
    return nullptr;
}

ScriptClass& script_class(lua_State* L, const class_rep* rep)
{
    const auto [iterator, fresh] = machine.classes.try_emplace(rep);
    ScriptClass& known = iterator->second;
    if (!fresh)
        return known;

    rep->get_default_table(L);
    known.functions = pop_table(L);
    const class_rep* native = rep;
    while (native && native->get_class_type() == class_rep::lua_class)
        native = native->bases().empty() ? nullptr : native->bases().front().base;
    if (native)
    {
        known.native = native;
        native->get_table(L);
        known.native_members = pop_table(L);
        native->get_default_table(L);
        known.native_functions = pop_table(L);
    }
    return known;
}

const class_rep* class_of(const TValue* value)
{
    if (!value || !tvisudata(value))
        return nullptr;
    const GCudata* data = udataV(value);
    const GCtab* metatable = tabref(data->metatable);
    if (!metatable || (metatable != machine.class_metatables[0] && metatable != machine.class_metatables[1]))
        return nullptr;
    return static_cast<const class_rep*>(uddata(data));
}

// The global a function hands its own arguments on to, when that is all it does:
//     function own:name(a, b) base.name(self, a, b) end        with or without a return
const GCstr* forwards_to(const GCproto* function, const GCstr* name, u32 values, bool returns)
{
    // (The first instruction is the function's header, which the compiler of traces rewrites.)
    const u32 size = function->sizebc;
    const u32 call = 3 + values;
    if ((function->flags & PROTO_VARARG) || function->numparams < values || (size != call + 1 && size != call + 2))
        return nullptr;

    const BCIns* code = proto_bc(function);
    const BCReg base = function->numparams;
    if (bc_op(code[1]) != BC_GGET || bc_a(code[1]) != base)
        return nullptr;
    if (bc_op(code[2]) != BC_TGETS || bc_a(code[2]) != base || bc_b(code[2]) != base ||
        gco2str(proto_kgc(function, ~ptrdiff_t(bc_c(code[2])))) != name)
        return nullptr;
    for (u32 i = 0; i < values; ++i)
    {
        const BCIns move = code[3 + i];
        if (bc_op(move) != BC_MOV || bc_a(move) != base + 1 + LJ_FR2 + i || bc_d(move) != i)
            return nullptr;
    }

    const bool tail = size == call + 1 && bc_op(code[call]) == BC_CALLT && bc_a(code[call]) == base &&
        bc_d(code[call]) == values + 1;
    const bool plain = !returns && size == call + 2 && bc_op(code[call]) == BC_CALL && bc_a(code[call]) == base &&
        bc_b(code[call]) == 1 && bc_c(code[call]) == values + 1 && bc_op(code[call + 1]) == BC_RET0;
    return tail || plain ? gco2str(proto_kgc(function, ~ptrdiff_t(bc_d(code[1])))) : nullptr;
}

// A script writes a member of a C++ class.
int write_native_class(lua_State* L)
{
    const auto* rep = static_cast<const class_rep*>(lua_touserdata(L, 1));
    if (!std::ranges::contains(machine.changed, rep))
        machine.changed.push_back(rep);
    return class_rep::lua_settable_dispatcher(L);
}
} // namespace

void ScriptMethod::on_new_machine(lua_State* L)
{
    ++machine.number;
    machine.classes.clear();
    machine.changed.clear();
    machine.index = pin(L, "__index");

    const class_registry* registry = class_registry::get_registry(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, registry->cpp_class());
    lua_pushcfunction(L, &write_native_class);
    lua_setfield(L, -2, "__newindex");
    machine.class_metatables[0] = pop_table(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, registry->lua_class());
    machine.class_metatables[1] = pop_table(L);
}

bool ScriptMethod::ends_native(const luabind::wrap_base& object, const std::type_info& own_class)
{
    const luabind::wrapped_self_t& self = luabind::detail::wrap_access::ref(object);
    lua_State* L = self.state();
    if (!L)
        return true;
    self.get(L);
    const GCudata* data = tvisudata(L->top - 1) ? udataV(L->top - 1) : nullptr;
    lua_pop(L, 1);
    if (!data)
        return true;

    if (m_machine != machine.number)
    {
        m_key = pin(L, m_name);
        m_machine = machine.number;
    }

    const class_rep* rep = static_cast<const object_rep*>(uddata(data))->crep();
    ScriptClass& own = script_class(L, rep);
    if (!own.native || std::ranges::contains(machine.changed, own.native))
        return false;
    if (own.type != &own_class)
    {
        if (!(rep->type() == luabind::type_id(own_class)))
            return false;
        own.type = &own_class;
    }

    const TValue* const end = find(own.native_functions, m_key);
    const TValue* value = find_member(data, m_key);
    // A member of luabind's own stands for what the class has under its name (do_call_member_selection).
    if (same_function(value, find(own.native_members, m_key)) || same_function(value, end))
        value = find(own.functions, m_key);
    for (u32 hops = 0; hops < 8; ++hops)
    {
        if (same_function(value, end))
            return true;
        if (!value || !tvisfunc(value) || !isluafunc(funcV(value)))
            return false;
        const GCfunc* function = funcV(value);
        const GCstr* base = forwards_to(funcproto(function), m_key, m_arguments + 1, m_returns);
        const class_rep* next = base ? class_of(find_global(tabref(function->l.env), base)) : nullptr;
        if (!next)
            return false;
        value = find(script_class(L, next).functions, m_key);
    }
    return false;
}
