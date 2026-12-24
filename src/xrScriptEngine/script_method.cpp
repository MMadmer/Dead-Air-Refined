// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "pch.hpp"
#include "script_method.hpp"
#include "script_call.hpp"

#include "xrCommon/xr_unordered_map.h"

#include <memory>

// The virtual machine is built without GC64 (docs/dead-air/DEPENDENCIES.md); its headers have to agree.
#ifndef LUAJIT_DISABLE_GC64
#define LUAJIT_DISABLE_GC64
#endif
#include <lj_bc.h>
#include <lj_obj.h>
extern "C"
{
#include <lj_state.h>
#include <lj_tab.h>
}

#include <luabind/detail/class_registry.hpp>
#include <luabind/detail/class_rep.hpp>
#include <luabind/detail/object_rep.hpp>
#include <luabind/wrapper_base.hpp>

namespace luabind
{
// weak_ref.cpp: the objects of all weak_refs by their ids.
LUABIND_API void get_weak_table(lua_State* L);
}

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
};

// What is known of one virtual machine. It lives in the machine's registry and ends with it.
struct Machine
{
    xr_vector<const GCstr*> names; // of the methods, by their indices, as the machine keeps them
    const GCstr* index{};          // "__index"
    GCtab* objects{};              // what luabind's weak_refs stand for, by their ids
    const GCtab* class_metatables[2]{};
    xr_unordered_map<const class_rep*, ScriptClass> classes;
    // The C++ classes a script has written into.
    xr_vector<const class_rep*> changed;
};

// The references of luaL_ref are above zero, and its two reserved ones are -1 and -2.
constexpr int place_of_record = -3;

constinit ScriptMethod* all_methods{};

// Reads the registry past the stack, so on any thread while the machine rests.
Machine& machine_of(lua_State* L)
{
    return *static_cast<Machine*>(uddata(udataV(lj_tab_getint(tabV(registry(L)), place_of_record))));
}

Machine& machine_of(const luabind::wrap_base& object)
{
    return machine_of(luabind::detail::wrap_access::ref(object).state());
}

Machine& add_record(lua_State* L)
{
    static_assert(alignof(Machine) <= 8, "the machine lays its userdata out by 8 bytes");
    Machine* const machine = std::construct_at(static_cast<Machine*>(lua_newuserdata(L, sizeof(Machine))));
    lua_createtable(L, 0, 1);
    lua_pushcfunction(L, [](lua_State* state) {
        std::destroy_at(static_cast<Machine*>(lua_touserdata(state, 1)));
        return 0;
    });
    lua_setfield(L, -2, "__gc");
    lua_setmetatable(L, -2);
    lua_rawseti(L, LUA_REGISTRYINDEX, place_of_record);
    return *machine;
}

// A string of the virtual machine that stays where it is.
const GCstr* pin(lua_State* L, pcstr text)
{
    lua_pushstring(L, text);
    const GCstr* string = strV(L->top - 1);
    luaL_ref(L, LUA_REGISTRYINDEX);
    return string;
}

// The table on top of the stack, taken off it. Something else keeps it alive.
GCtab* pop_table(lua_State* L)
{
    GCtab* table = lua_istable(L, -1) ? tabV(L->top - 1) : nullptr;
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
const TValue* find_global(const Machine& machine, const GCtab* environment, const GCstr* name)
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

// Takes in a class and those it is made from: a script's function hands a call on to one of them.
void learn(lua_State* L, Machine& machine, const class_rep* rep)
{
    if (machine.classes.contains(rep))
        return;
    ScriptClass own;
    rep->get_default_table(L);
    own.functions = pop_table(L);
    const class_rep* native = rep;
    while (native && native->get_class_type() == class_rep::lua_class)
        native = native->bases().empty() ? nullptr : native->bases().front().base;
    if (native)
    {
        own.native = native;
        native->get_table(L);
        own.native_members = pop_table(L);
        native->get_default_table(L);
        own.native_functions = pop_table(L);
    }
    machine.classes.emplace(rep, own);
    for (const auto& base : rep->bases())
        learn(L, machine, base.base);
}

const ScriptClass* class_known(const Machine& machine, const class_rep* rep)
{
    const auto found = machine.classes.find(rep);
    return found == machine.classes.end() ? nullptr : &found->second;
}

const class_rep* class_of(const Machine& machine, const TValue* value)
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

// The object's half in the virtual machine, null once it is gone.
GCudata* script_half(const Machine& machine, const luabind::wrap_base& object)
{
    const TValue* self = lj_tab_getint(machine.objects, luabind::detail::wrap_access::ref(object).id());
    return self && tvisudata(self) ? udataV(self) : nullptr;
}

// Reads the virtual machine's tables and changes nothing. The class the answer waits for, when nothing is known of it
// yet, goes to `unknown`.
bool call_ends_native(const Machine& machine, const luabind::wrap_base& object, const std::type_info& own_class,
    const GCstr* name, u32 arguments, bool returns, const class_rep*& unknown)
{
    const GCudata* data = script_half(machine, object);
    if (!data)
        return true;

    const class_rep* rep = static_cast<const object_rep*>(uddata(data))->crep();
    const ScriptClass* own = class_known(machine, rep);
    if (!own)
    {
        unknown = rep;
        return false;
    }
    if (!own->native || std::ranges::contains(machine.changed, own->native) || !(rep->type() == luabind::type_id(own_class)))
        return false;

    const TValue* const end = find(own->native_functions, name);
    const TValue* value = find_member(data, name);
    // A member of luabind's own stands for what the class has under its name (do_call_member_selection).
    if (same_function(value, find(own->native_members, name)) || same_function(value, end))
        value = find(own->functions, name);
    for (u32 hops = 0; hops < 8; ++hops)
    {
        if (same_function(value, end))
            return true;
        if (!value || !tvisfunc(value) || !isluafunc(funcV(value)))
            return false;
        const GCfunc* function = funcV(value);
        const GCstr* base = forwards_to(funcproto(function), name, arguments + 1, returns);
        const class_rep* next = base ? class_of(machine, find_global(machine, tabref(function->l.env), base)) : nullptr;
        if (!next)
            return false;
        const ScriptClass* known = class_known(machine, next);
        if (!known)
        {
            unknown = next;
            return false;
        }
        value = find(known->functions, name);
    }
    return false;
}

// A script writes a member of a C++ class.
int write_native_class(lua_State* L)
{
    const auto* rep = static_cast<const class_rep*>(lua_touserdata(L, 1));
    Machine& machine = machine_of(L);
    if (!std::ranges::contains(machine.changed, rep))
        machine.changed.push_back(rep);
    return class_rep::lua_settable_dispatcher(L);
}
} // namespace

ScriptMethod::ScriptMethod(pcstr name, u32 arguments, bool returns)
    : m_name(name), m_arguments(arguments), m_returns(returns), m_index(all_methods ? all_methods->m_index + 1 : 0),
      m_next(std::exchange(all_methods, this))
{
}

void ScriptMethod::on_new_machine(lua_State* L)
{
    Machine& machine = add_record(L);
    machine.index = pin(L, "__index");
    machine.names.resize(all_methods ? all_methods->m_index + 1 : 0);
    for (const ScriptMethod* method = all_methods; method; method = method->m_next)
        machine.names[method->m_index] = pin(L, method->m_name);

    luabind::get_weak_table(L);
    machine.objects = pop_table(L);

    const class_registry* registry = class_registry::get_registry(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, registry->cpp_class());
    lua_pushcfunction(L, &write_native_class);
    lua_setfield(L, -2, "__newindex");
    machine.class_metatables[0] = pop_table(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, registry->lua_class());
    machine.class_metatables[1] = pop_table(L);
}

bool ScriptMethod::ends_native(const luabind::wrap_base& object, const std::type_info& own_class) const
{
    Machine& machine = machine_of(object);
    for (;;)
    {
        const class_rep* unknown = nullptr;
        const bool native =
            call_ends_native(machine, object, own_class, machine.names[m_index], m_arguments, m_returns, unknown);
        if (!unknown)
            return native;
        learn(luabind::detail::wrap_access::ref(object).state(), machine, unknown);
    }
}

bool ScriptMethod::known_native(const luabind::wrap_base& object, const std::type_info& own_class) const
{
    const Machine& machine = machine_of(object);
    const class_rep* unknown = nullptr;
    return call_ends_native(machine, object, own_class, machine.names[m_index], m_arguments, m_returns, unknown);
}

void ScriptMethod::push(const luabind::wrap_base& object) const
{
    const luabind::weak_ref& reference = luabind::detail::wrap_access::ref(object);
    lua_State* L = reference.state();
    const Machine& machine = machine_of(L);
    GCudata* self = script_half(machine, object);
    if (!self)
        throw luabind::unresolved_name("Attempt to call a function of an object the scripts have dropped", m_name);

    const TValue* value = find_member(self, machine.names[m_index]);
    if (value && tvisfunc(value) && isluafunc(funcV(value)))
    {
        setfuncV(L, L->top, funcV(value));
        incr_top(L);
        setudataV(L, L->top, self);
        incr_top(L);
        return;
    }

    // The C++ class's own function, or something else a script has put there.
    reference.get(L);
    luabind::detail::do_call_member_selection(L, m_name);
    if (lua_isnil(L, -1))
        throw luabind::unresolved_name("Attempt to call nonexistent function", m_name);
    reference.get(L);
}

ScriptCall::ScriptCall(lua_State* L) : m_state(L), m_top(lua_gettop(L)), m_handler(0)
{
    if (const luabind::pcall_callback_fun push_handler = luabind::get_pcall_callback())
    {
        push_handler(L);
        m_handler = m_top + 1;
    }
}

void ScriptCall::run(const int arguments, const int results) const
{
    if (lua_pcall(m_state, arguments, results, m_handler))
        throw luabind::error(m_state);
}
