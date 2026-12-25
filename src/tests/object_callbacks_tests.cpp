// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the scripts listen to on one object: who is told, in what order, and what a handler may change while it runs.
#include "xrCore/xrCore.h"
#include "Include/xrAPI/xrAPI.h"
#include "xrScriptEngine/script_space_forward.hpp"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrGame/object/object_callbacks.h"

#include "check.h"

namespace
{
constexpr auto hit = GameObject::eHit;
constexpr auto death = GameObject::eDeath;
// Shares its bit with eHit: a number a script made up.
constexpr auto stranger = GameObject::ECallbackType(u32(GameObject::eHit) + 64);

ObjectCallbacks* asked;

struct Machine
{
    lua_State* L{luaL_newstate()};

    Machine()
    {
        if (!luabind::allocator)
        {
            luabind::allocator = [](void*, const void* pointer, size_t size) -> void* {
                if (size)
                    return xr_realloc(const_cast<void*>(pointer), size);
                void* memory = const_cast<void*>(pointer);
                xr_free(memory);
                return nullptr;
            };
        }
        luaL_openlibs(L);
        luabind::open(L);
        lua_pushcfunction(L, [](lua_State* L) {
            asked->slot(GameObject::ECallbackType(lua_tointeger(L, 1))).set(global(L, lua_tostring(L, 2)));
            return 0;
        });
        lua_setglobal(L, "listen");
        lua_pushcfunction(L, [](lua_State*) {
            asked->clear();
            return 0;
        });
        lua_setglobal(L, "clear");
        CHECK(!luaL_dostring(L, "log = '' "
                                "function a(n) log = log .. 'a' .. n end "
                                "function b(n) log = log .. 'b' .. n end "
                                "function many(n) for type = 100, 160 do listen(type, 'b') end listen(n, 'a') a(n) end "
                                "function once(n) clear() a(n) end"));
    }
    ~Machine() { lua_close(L); }

    static luabind::object global(lua_State* L, pcstr name)
    {
        lua_getglobal(L, name);
        luabind::object value(luabind::from_stack(L, -1));
        lua_pop(L, 1);
        return value;
    }
    luabind::object function(pcstr name) const { return global(L, name); }

    std::string log() const
    {
        lua_getglobal(L, "log");
        std::string text = lua_tostring(L, -1);
        lua_pop(L, 1);
        lua_pushstring(L, "");
        lua_setglobal(L, "log");
        return text;
    }
};
} // namespace

TEST(object_callbacks, nobody_listens_until_a_type_is_set)
{
    const Machine machine;
    ObjectCallbacks callbacks;
    CHECK(!callbacks.find(hit) && !callbacks.find(death) && !callbacks.find(stranger));

    callbacks.slot(hit).set(machine.function("a"));
    CHECK(callbacks.find(hit) && !callbacks.find(death) && !callbacks.find(stranger));
    callbacks.slot(stranger).set(machine.function("b"));
    callbacks.find(hit)(1);
    callbacks.find(stranger)(2);
    callbacks.find(death)(3);
    CHECK(machine.log() == "a1b2");

    callbacks.slot(hit).set(machine.function("b"));
    callbacks.find(hit)(4);
    CHECK(machine.log() == "b4");
    callbacks.slot(hit).clear();
    CHECK(!callbacks.find(hit) && callbacks.find(stranger));
}

TEST(object_callbacks, subscribers_outlive_a_clearing)
{
    const Machine machine;
    ObjectCallbacks callbacks;
    callbacks.slot(hit).set(machine.function("a"));
    callbacks.slot(hit).add_subscriber("second", 5, machine.function("b"));
    callbacks.slot(hit).add_subscriber("first", 1, machine.function("a"));
    callbacks.find(hit)(1);
    CHECK(machine.log() == "a1a1b1");
    callbacks.clear();
    CHECK(callbacks.find(hit));
    callbacks.find(hit)(2);
    CHECK(machine.log() == "a2b2");
    CHECK(callbacks.slot(hit).remove_subscriber("first") && callbacks.slot(hit).remove_subscriber("second"));
    CHECK(!callbacks.find(hit));
}

TEST(object_callbacks, a_handler_sets_and_clears_others_while_it_runs)
{
    const Machine machine;
    ObjectCallbacks callbacks;
    asked = &callbacks;
    callbacks.slot(hit).set(machine.function("many"));
    callbacks.slot(hit).add_subscriber("after", 0, machine.function("b"));
    const ObjectCallbacks::Callback& listener = callbacks.find(hit);
    listener(int(hit));
    CHECK(&listener == &callbacks.find(hit));
    const std::string of_hit = std::to_string(int(hit));
    CHECK(machine.log() == "a" + of_hit + "b" + of_hit);
    listener(int(hit));
    CHECK(machine.log() == "a" + of_hit + "b" + of_hit);
    CHECK(callbacks.find(GameObject::ECallbackType(160)));

    callbacks.slot(death).set(machine.function("once"));
    callbacks.find(death)(7);
    CHECK(machine.log() == "a7");
    CHECK(!callbacks.find(death));
    asked = nullptr;
}
