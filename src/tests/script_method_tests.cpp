// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which calls of a script class's virtual functions end in the C++ class's own: what ScriptMethod says of a class, and
// that what it says is what a call through the scripts does; and which function such a call finds.
#include "xrCore/xrCore.h"
#include "Include/xrAPI/xrAPI.h"
#include "xrScriptEngine/script_space_forward.hpp"
#include "xrScriptEngine/script_engine.hpp"
#include "xrScriptEngine/script_call.hpp"

#include <luabind/luabind.hpp>

#include "check.h"

#include <atomic>
#include <thread>

namespace
{
struct Thing
{
    int written{};

    virtual ~Thing() = default;
    virtual void write(int value) { written += value; }
    virtual int count(int a, int b) { return a * 10 + b; }
    virtual bool ready() { return true; }
};

constexpr const ScriptMethod& write_method = script_method<"write", 1, false>;
constexpr const ScriptMethod& count_method = script_method<"count", 2, true>;
constexpr const ScriptMethod& ready_method = script_method<"ready", 0, true>;

u32 native_calls;

struct ThingWrapper : Thing, luabind::wrap_base
{
    void write(int value) override { call_script_method<"write">(*this, value); }
    int count(int a, int b) override { return call_script_method<"count", int>(*this, a, b); }
    bool ready() override { return call_script_method<"ready", bool>(*this); }

    static void write_static(Thing* self, int value)
    {
        ++native_calls;
        self->Thing::write(value);
    }
    static int count_static(Thing* self, int a, int b)
    {
        ++native_calls;
        return self->Thing::count(a, b);
    }
    static bool ready_static(Thing* self)
    {
        ++native_calls;
        return self->Thing::ready();
    }
};

Thing* taken;
void take(Thing* thing) { taken = thing; }

void* allocate(void*, const void* pointer, size_t size)
{
    if (size)
        return xr_realloc(const_cast<void*>(pointer), size);
    void* memory = const_cast<void*>(pointer);
    xr_free(memory);
    return nullptr;
}

// A virtual machine of the test's own with the class in it.
struct Machine
{
    lua_State* L{};
    // The engine's handler belongs to the engine's machines.
    const luabind::pcall_callback_fun handler{luabind::get_pcall_callback()};

    Machine()
    {
        luabind::set_pcall_callback(nullptr);
        if (!luabind::allocator)
            luabind::allocator = &allocate;
        luabind::disable_super_deprecation();
        L = luaL_newstate();
        luaL_openlibs(L);
        luabind::open(L);
        ScriptMethod::on_new_machine(L);
        luabind::module(L)
        [
            luabind::def("take", &take),
            luabind::class_<Thing, luabind::no_bases, luabind::default_holder, ThingWrapper>("thing")
                .def(luabind::constructor<>())
                .def("write", &Thing::write, &ThingWrapper::write_static)
                .def("count", &Thing::count, &ThingWrapper::count_static)
                .def("ready", &Thing::ready, &ThingWrapper::ready_static)
        ];
    }

    ~Machine()
    {
        lua_close(L);
        luabind::set_pcall_callback(handler);
    }

    void run(pcstr text)
    {
        if (!luaL_dostring(L, text))
            return;
        CHECK(false, "%s", lua_tostring(L, -1));
        lua_pop(L, 1);
    }

    // Runs the text, which takes an object, and holds what is said of its three functions.
    void expect(pcstr text, bool write, bool count, bool ready)
    {
        run(text);
        ThingWrapper& object = dynamic_cast<ThingWrapper&>(*taken);
        const int top = lua_gettop(L);
        CHECK(write_method.ends_native(object, typeid(Thing)) == write, "write: %s", text);
        CHECK(count_method.ends_native(object, typeid(Thing)) == count, "count: %s", text);
        CHECK(ready_method.ends_native(object, typeid(Thing)) == ready, "ready: %s", text);
        CHECK(lua_gettop(L) == top);

        native_calls = object.written = 0;
        if (write)
        {
            object.write(3);
            CHECK(object.written == 3);
        }
        if (count)
            CHECK(object.count(2, 5) == 25);
        if (ready)
            CHECK(object.ready());
        CHECK(native_calls == u32(write) + u32(count) + u32(ready));
    }
};

constexpr pcstr hands_on =
    "class 'hands' (thing) function hands:__init() super() end\n"
    "function hands:write(v) thing.write(self, v) end\n"
    "function hands:count(a, b) return thing.count(self, a, b) end\n"
    "function hands:ready() return thing.ready(self) end\n";
} // namespace

TEST(script_method, classes)
{
    Machine machine;
    machine.expect("o = thing() take(o)", true, true, true);
    machine.expect("class 'plain' (thing) function plain:__init() super() end p = plain() take(p)", true, true, true);
    machine.run(hands_on);
    machine.expect("h = hands() take(h)", true, true, true);
    machine.expect("for i = 1, 400 do h:write(1) h:count(1, 2) h:ready() end take(h)", true, true, true);
    machine.expect("class 'child' (hands) function child:__init() super() end\n"
        "function child:write(v) hands.write(self, v) end c = child() take(c)", true, true, true);
    machine.expect("class 'more' (thing) function more:__init() super() end\n"
        "function more:write(v, x) thing.write(self, v) end m = more() take(m)", true, true, true);
}

TEST(script_method, what_a_script_does_itself)
{
    Machine machine;
    machine.expect("class 'swaps' (thing) function swaps:__init() super() end\n"
        "function swaps:write(v) thing.write(self, v + 1) end\n"
        "function swaps:count(a, b) return thing.count(self, b, a) end\n"
        "function swaps:ready() thing.ready(self) return true end s = swaps() take(s)", false, false, false);
    machine.expect("class 'drops' (thing) function drops:__init() super() end\n"
        "function drops:write(v) end\n"
        "function drops:count(a, b) thing.count(self, a, b) end\n"
        "function drops:ready() return not thing.ready(self) end d = drops() take(d)", false, false, false);
    machine.expect("local up = thing class 'upvalue' (thing) function upvalue:__init() super() end\n"
        "function upvalue:write(v) up.write(self, v) end u = upvalue() take(u)", false, true, true);
}

TEST(script_method, what_changes_later)
{
    Machine machine;
    machine.run(hands_on);
    machine.expect("h = hands() take(h)", true, true, true);
    machine.expect("function hands:write(v) thing.write(self, 2 * v) end", false, true, true);
    machine.expect("function hands:write(v) thing.write(self, v) end", true, true, true);
    machine.expect("h.write = function(self, v) thing.write(self, 9) end", false, true, true);
    machine.expect("h = hands() take(h) kept = thing thing = { write = kept.write, count = kept.count }", false, false, false);
    machine.expect("thing = kept", true, true, true);
    machine.expect("local was = thing.write thing.write = function(self, v) was(self, v) end", false, false, false);
    machine.expect("take(thing())", false, false, false);
}

TEST(script_method, another_machine)
{
    for (u32 i = 0; i < 2; ++i)
    {
        Machine machine;
        machine.run(hands_on);
        machine.expect("h = hands() take(h)", true, true, true);
    }
}

TEST(script_method, two_machines_at_once)
{
    Machine first;
    first.run(hands_on);
    first.expect("h = hands() take(h)", true, true, true);
    const ThingWrapper& object = dynamic_cast<ThingWrapper&>(*taken);
    {
        // The second one knows its own classes, and what is written there is written there alone.
        Machine second;
        second.run(hands_on);
        second.expect("h = hands() take(h)", true, true, true);
        second.expect("local was = thing.write thing.write = function(self, v) was(self, v) end", false, false, false);
        second.expect("function hands:count(a, b) return a end", false, false, false);
        CHECK(write_method.ends_native(object, typeid(Thing)) && count_method.known_native(object, typeid(Thing)));
        CHECK((call_script_method<"count", int>(object, 2, 5) == 25));
    }
    CHECK((write_method.known_native(object, typeid(Thing)) && call_script_method<"count", int>(object, 2, 5) == 25));
    first.expect("class 'late' (hands) function late:__init() super() end l = late() take(l)", true, true, true);
}

TEST(script_method, any_thread_while_the_machine_rests)
{
    constexpr u32 objects = 64;
    Machine machine;
    machine.run(hands_on);
    machine.run("class 'drops' (thing) function drops:__init() super() end function drops:write(v) end all = {}");
    const ThingWrapper* things[objects];
    for (u32 i = 0; i < objects; ++i)
    {
        machine.run(i % 2 ? "all[#all + 1] = hands() take(all[#all])" : "all[#all + 1] = drops() take(all[#all])");
        things[i] = &dynamic_cast<ThingWrapper&>(*taken);
    }
    CHECK(!count_method.known_native(*things[0], typeid(Thing)) && !count_method.known_native(*things[1], typeid(Thing)));
    CHECK(count_method.ends_native(*things[0], typeid(Thing)) && count_method.ends_native(*things[1], typeid(Thing)));

    std::atomic<u32> wrong{};
    std::thread threads[4];
    for (std::thread& thread : threads)
        thread = std::thread([&] {
            for (u32 i = 0; i < 1000 * objects; ++i)
            {
                const ThingWrapper& thing = *things[i % objects];
                wrong += write_method.known_native(thing, typeid(Thing)) != (i % 2 != 0);
                wrong += !count_method.known_native(thing, typeid(Thing));
            }
        });
    for (std::thread& thread : threads)
        thread.join();
    CHECK(!wrong, "%u answers", wrong.load());
}

TEST(script_method, a_call_finds_what_is_there_now)
{
    Machine machine;
    const auto counts = [&machine](pcstr text) {
        machine.run(text);
        const int top = lua_gettop(machine.L);
        const int answer = taken->count(2, 5);
        CHECK(lua_gettop(machine.L) == top);
        return answer;
    };
    CHECK(counts("class 'old' (thing) function old:__init() super() end\n"
                 "class 'new' (old) function new:__init() super() end n = new() take(n)") == 25);
    CHECK(counts("function old:count(a, b) return a + b end") == 25); // a class takes its base's functions when it is made
    CHECK(counts("class 'late' (old) function late:__init() super() end n = late() take(n)") == 7);
    CHECK(counts("function late:count(a, b) return thing.count(self, a, b) + 1 end") == 26);
    CHECK(counts("n.count = function(self, a, b) return a - b end") == -3);
    CHECK(counts("n.count = coroutine.wrap(function(self, a, b) return a * b end)") == 10); // not a function of Lua's
    CHECK(counts("n.count = nil") == 26);
}

TEST(script_method, an_error_leaves_the_stack_as_it_was)
{
    Machine machine;
    machine.run("class 'fails' (thing) function fails:__init() super() end\n"
                "function fails:count(a, b) error('no count') end f = fails() take(f)");
    const ThingWrapper& object = dynamic_cast<ThingWrapper&>(*taken);
    lua_pushinteger(machine.L, 11);
    const int top = lua_gettop(machine.L);

    bool told = false;
    try
    {
        call_script_method<"count", int>(object, 1, 2);
    }
    catch (const luabind::error& error)
    {
        told = strstr(error.what(), "no count");
    }
    CHECK(told && lua_gettop(machine.L) == top);

    told = false;
    try
    {
        call_script_method<"nobody_has_it">(object);
    }
    catch (const luabind::unresolved_name&)
    {
        told = true;
    }
    CHECK(told && lua_gettop(machine.L) == top && lua_tointeger(machine.L, -1) == 11);
    lua_pop(machine.L, 1);
}

TEST(script_method_bench, a_call)
{
    Machine machine;
    machine.run("class 'does' (thing) function does:__init() super() end function does:count(a, b) return a end\n"
                "d = does() take(d)");
    const ThingWrapper& object = dynamic_cast<ThingWrapper&>(*taken);
    constexpr u32 rounds = 1000000;
    int sum = 0;
    const tests::Stopwatch by_name;
    for (u32 i = 0; i < rounds; ++i)
        sum += luabind::call_member<int>(&object, "count", 1, 2);
    const double names = by_name.ms();
    const tests::Stopwatch by_method;
    for (u32 i = 0; i < rounds; ++i)
        sum += call_script_method<"count", int>(object, 1, 2);
    CHECK(sum == 2 * int(rounds));
    printf("    by its name %.0f ns, as a method %.0f ns\n", names * 1e6 / rounds, by_method.ms() * 1e6 / rounds);
}
