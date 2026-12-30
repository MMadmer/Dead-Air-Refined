// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch_script.h"

#include "script/effects_script.h"

#include "object/GameObject.h"
#include "object/Level.h"
#include "object/script_game_object.h"

#include "Include/xrRender/Kinematics.h"
#include "xrEngine/EffectBody.h"
#include "xrEngine/EffectStage.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrScriptEngine/script_engine.hpp"

#include <bit>

namespace
{
using effects::Kind;
using luabind::object;

EffectStage* stage() { return g_pGamePersistent && g_pGamePersistent->HasEffects() ? &g_pGamePersistent->Effects() : nullptr; }
effects::Player* player() { return stage() ? &stage()->player() : nullptr; }

// The numbers of a number, a truth, a vector or a list of up to four; how many there are, 0 for anything else.
u32 read(const object& value, float (&numbers)[4])
{
    switch (luabind::type(value))
    {
    case LUA_TNUMBER: numbers[0] = luabind::object_cast<float>(value); return 1;
    case LUA_TBOOLEAN: numbers[0] = luabind::object_cast<bool>(value); return 1;
    case LUA_TTABLE:
        for (u32 i = 0; i < std::size(numbers); ++i)
        {
            const object one = value[i + 1];
            if (luabind::type(one) != LUA_TNUMBER)
                return i;
            numbers[i] = luabind::object_cast<float>(one);
        }
        return u32(std::size(numbers));
    case LUA_TUSERDATA:
        if (const auto vector = luabind::object_cast_nothrow<Fvector>(value, std::optional<Fvector>()); vector)
        {
            std::copy_n(&vector->x, 3, numbers);
            return 3;
        }
        return 0;
    default: return 0;
    }
}

object made(lua_State* state, const Kind kind, const u32 width, const float* const numbers)
{
    if (kind == Kind::Truth)
        return object(state, numbers[0] != 0);
    if (width == 1)
        return object(state, numbers[0]);
    if (width == 3)
        return object(state, Fvector{numbers[0], numbers[1], numbers[2]});
    object list = luabind::newtable(state);
    for (u32 i = 0; i < width; ++i)
        list[i + 1] = numbers[i];
    return list;
}

void complain(pcstr what, pcstr name) { GEnv.ScriptEngine->script_log(LuaMessageType::Error, "effects: %s '%s'", what, name); }

// A record of a channel out of a table of its names.
bool read_record(const std::string_view channel, const object& record, xr_vector<float>& numbers)
{
    const effects::Layout* const layout = player() ? player()->record_of(channel) : nullptr;
    if (!layout)
        return false; // no effect that knows of it has played yet
    numbers.assign(layout->slots, 0.f);
    if (luabind::type(record) != LUA_TTABLE)
        return true;
    for (const effects::Layout::Entry& entry : layout->entries)
    {
        const object value = record[entry.name.c_str()];
        if (luabind::type(value) == LUA_TNIL)
            continue;
        float given[4]{};
        if (read(value, given) != entry.type.width)
        {
            complain("a record has another kind of", entry.name.c_str());
            continue;
        }
        for (u32 i = 0; i < entry.type.width; ++i)
            numbers[entry.slot + i] = entry.type.kind == Kind::Float ? given[i]
                : entry.type.kind == Kind::Int                       ? std::bit_cast<float>(s32(given[i]))
                                                                     : std::bit_cast<float>(given[i] != 0 ? ~0u : 0u);
    }
    return true;
}

Fmatrix towards(const Fvector& place, const Fvector& direction)
{
    Fmatrix matrix;
    matrix.identity();
    matrix.k.normalize_safe(direction);
    Fvector::generate_orthonormal_basis(matrix.k, matrix.j, matrix.i);
    matrix.c = place;
    return matrix;
}

class ScriptEffect
{
    effects::Handle m_handle;

    effects::Agent agent(pcstr emitter, const u32 id) const { return {m_handle, player() ? player()->emitter_of(m_handle, emitter) : effects::no_slot, id}; }

public:
    ScriptEffect() = default;
    explicit ScriptEffect(const effects::Handle handle) : m_handle(handle) {}

    bool playing() const { return player() && player()->is_playing(m_handle); }
    void stop() { with([&](effects::Player& of) { of.stop(m_handle); }); }
    void remove() { with([&](effects::Player& of) { of.remove(m_handle); }); }
    void restart() { with([&](effects::Player& of) { of.restart(m_handle); }); }
    void pause(const bool paused) { with([&](effects::Player& of) { of.pause(m_handle, paused); }); }
    void hide(const bool hidden) { with([&](effects::Player& of) { of.hide(m_handle, hidden); }); }
    void set_speed(const float speed) { with([&](effects::Player& of) { of.set_speed(m_handle, speed); }); }

    void move_to(const Fvector& place)
    {
        with([&](effects::Player& of) {
            effects::Placement now = of.place_of(m_handle);
            now.position = place;
            of.place(m_handle, now);
        });
    }
    void turn_to(const Fvector& place, const Fvector& direction) { put(towards(place, direction)); }
    void put(const Fmatrix& matrix) { with([&](effects::Player& of) { of.place(m_handle, effects::Placement::of(matrix)); }); }
    Fvector position() const { return playing() ? player()->place_of(m_handle).position : Fvector{0, 0, 0}; }
    u32 count() const { return playing() ? player()->particles_of(m_handle) : 0; }

    bool set(pcstr name, const object& value)
    {
        if (!playing())
            return false;
        float numbers[4]{};
        if (const u32 width = read(value, numbers))
            return player()->set(m_handle, name, {numbers, width});
        complain("no number, truth, vector or list was given for", name);
        return false;
    }
    bool tell(pcstr channel, const object& record)
    {
        xr_vector<float> numbers;
        return playing() && read_record(channel, record, numbers) && player()->tell(m_handle, channel, numbers);
    }
    luabind::string save() const
    {
        const std::vector<u8> bytes = playing() ? player()->keep(m_handle) : std::vector<u8>();
        return {reinterpret_cast<pcstr>(bytes.data()), bytes.size()};
    }

    // ---- those of a crowd
    object near_to(pcstr emitter, const Fvector& place, const float radius) const
    {
        lua_State* const state = GEnv.ScriptEngine->lua();
        object list = luabind::newtable(state);
        if (playing())
        {
            int at = 0;
            for (const u32 id : player()->agents_near(m_handle, player()->emitter_of(m_handle, emitter), place, radius))
                list[++at] = id;
        }
        return list;
    }
    u32 call(pcstr emitter, pcstr signal, const Fvector& place, const float radius, const float power)
    {
        return playing() ? player()->call(m_handle, player()->emitter_of(m_handle, emitter), signal, place, radius, power) : 0;
    }
    bool call_one(pcstr emitter, const u32 id, pcstr signal, const Fvector& place, const float power)
    {
        return playing() && player()->call(agent(emitter, id), signal, place, power);
    }
    object get_of(pcstr emitter, const u32 id, pcstr name) const
    {
        lua_State* const state = GEnv.ScriptEngine->lua();
        const effects::Agent who = agent(emitter, id);
        const auto value = playing() ? player()->get(who, name) : std::nullopt;
        const auto type = value ? player()->type_of(who, name) : std::nullopt;
        return type ? made(state, type->kind, type->width, value->data()) : object();
    }
    bool set_of(pcstr emitter, const u32 id, pcstr name, const object& value)
    {
        const effects::Agent who = agent(emitter, id);
        const auto type = playing() ? player()->type_of(who, name) : std::nullopt;
        float numbers[4]{};
        return type && read(value, numbers) == type->width && player()->set(who, name, {numbers, type->width});
    }
    bool remove_one(pcstr emitter, const u32 id) { return playing() && player()->remove(agent(emitter, id)); }

private:
    template <typename Do>
    void with(Do&& act) const
    {
        if (effects::Player* const of = player())
            act(*of);
    }
};

struct OnObject
{
    effects::Handle effect;
    const CGameObject* object;
    u16 id, bone;
    std::shared_ptr<EffectBody> body; // when its particles hold to it
};
struct Listener
{
    u32 number;
    xr_string channel;
    luabind::functor<void> says;
};
struct Said
{
    xr_string channel;
    xr_vector<float> numbers;
    effects::Handle by;
};
xr_vector<OnObject> s_on_objects;
xr_vector<effects::Handle> s_begun; // by scripts: they go with them
xr_vector<Listener> s_listeners;
xr_vector<Said> s_said;
u32 s_last_listener = 0;

ScriptEffect begun(const effects::Handle handle)
{
    if (handle)
        s_begun.push_back(handle);
    return ScriptEffect(handle);
}

Fmatrix place_on(const CGameObject& object, const u16 bone)
{
    IKinematics* const model = bone == BI_NONE || !object.Visual() ? nullptr : object.Visual()->dcast_PKinematics();
    return model ? Fmatrix().mul_43(object.XFORM(), model->LL_GetTransform(bone)) : object.XFORM();
}

ScriptEffect play(pcstr name, const Fmatrix& place)
{
    effects::Player* const of = player();
    return begun(of ? of->play(name, {.place = effects::Placement::of(place)}) : effects::Handle{});
}
ScriptEffect play_at(pcstr name, const Fvector& place) { return play(name, Fmatrix().translate(place)); }
ScriptEffect play_towards(pcstr name, const Fvector& place, const Fvector& direction) { return play(name, towards(place, direction)); }

ScriptEffect play_on_bone(CScriptGameObject* const whose, pcstr name, pcstr bone_name)
{
    effects::Player* const of = player();
    if (!of || !whose)
        return ScriptEffect();
    CGameObject& object = whose->object();
    IKinematics* const model = object.Visual() ? object.Visual()->dcast_PKinematics() : nullptr;
    const u16 bone = model && bone_name && *bone_name ? model->LL_BoneID(bone_name) : BI_NONE;
    std::shared_ptr<EffectBody> body;
    if (const auto effect = stage()->bank().find(name); model && effect && effect->asks_body)
    {
        body = std::make_shared<EffectBody>();
        body->Follow(*model, object.XFORM(), 0);
    }
    const effects::Handle handle = of->play(name, {.place = effects::Placement::of(place_on(object, bone)), .body = body});
    if (handle)
        s_on_objects.push_back({handle, &object, object.ID(), bone, body});
    return begun(handle);
}
ScriptEffect play_on(CScriptGameObject* const whose, pcstr name) { return play_on_bone(whose, name, nullptr); }

ScriptEffect load(const luabind::string& bytes)
{
    effects::Player* const of = player();
    return begun(of ? of->restore({reinterpret_cast<const u8*>(bytes.data()), bytes.size()}) : effects::Handle{});
}

bool exists(pcstr name) { return stage() && stage()->bank().find(name); }

bool tell(pcstr channel, const object& record)
{
    xr_vector<float> numbers;
    return read_record(channel, record, numbers) && player()->tell(channel, numbers);
}

u32 listen(pcstr channel, const luabind::functor<void>& says)
{
    s_listeners.push_back({++s_last_listener, channel, says});
    if (effects::Player* const of = player())
        of->listen(effects::Ear::Script, [](const effects::Heard& heard) {
            if (std::ranges::contains(s_listeners, heard.channel, [](const Listener& one) { return std::string_view(one.channel); }))
                s_said.push_back({xr_string(heard.channel), {heard.numbers.begin(), heard.numbers.end()}, heard.by});
        });
    return s_last_listener;
}
void forget(const u32 number)
{
    std::erase_if(s_listeners, [&](const Listener& one) { return one.number == number; });
}

u32 add_place(pcstr kind, const Fvector& place, const Fvector& direction)
{
    return stage() ? stage()->crowds().places().add({effects::number_of_kind(kind), place, direction}) : 0;
}
void remove_place(const u32 place)
{
    if (stage())
        stage()->crowds().places().remove(place);
}
bool is_taken(const u32 place) { return stage() && stage()->crowds().places().is_taken(place); }

u32 add_lane(pcstr kind, const object& points)
{
    std::vector<Fvector> all;
    if (luabind::type(points) == LUA_TTABLE)
        for (int i = 1;; ++i)
        {
            const auto point = luabind::object_cast_nothrow<Fvector>(points[i], std::optional<Fvector>());
            if (!point)
                break;
            all.push_back(*point);
        }
    const u32 lane = stage() ? stage()->crowds().lanes().add(effects::number_of_kind(kind), all) : 0;
    if (!lane)
        complain("a lane needs two points at least:", kind);
    return lane;
}
void lead_lane(const u32 from, const u32 to)
{
    if (stage() && !stage()->crowds().lanes().lead(from, to))
        complain("there is no such lane:", (std::to_string(from) + ", " + std::to_string(to)).c_str());
}
void open_lane(const u32 lane, const bool is_open)
{
    if (stage() && !stage()->crowds().lanes().open(lane, is_open))
        complain("there is no such lane:", std::to_string(lane).c_str());
}
} // namespace

namespace EffectsScript
{
void Update()
{
    effects::Player* const of = player();
    if (!of)
        return;
    std::erase_if(s_begun, [&](const effects::Handle effect) { return !of->is_playing(effect); });
    std::erase_if(s_on_objects, [&](const OnObject& one) {
        if (!of->is_playing(one.effect))
            return true;
        const IGameObject* const now = Level().Objects.net_Find(one.id);
        if (now != one.object || now->getDestroy())
        {
            of->stop(one.effect);
            return true;
        }
        of->place(one.effect, effects::Placement::of(place_on(*one.object, one.bone)));
        if (one.body)
            one.body->Follow(*one.object->Visual()->dcast_PKinematics(), one.object->XFORM(), Device.fTimeDelta);
        return false;
    });

    // Whoever is told may play, listen and tell again.
    for (const Said& said : std::exchange(s_said, {}))
    {
        const effects::Layout* const layout = of->record_of(said.channel);
        if (!layout || layout->slots != said.numbers.size())
            continue;
        object record = luabind::newtable(GEnv.ScriptEngine->lua());
        for (const effects::Layout::Entry& entry : layout->entries)
        {
            float numbers[4]{};
            for (u32 i = 0; i < entry.type.width; ++i)
            {
                const float number = said.numbers[entry.slot + i];
                numbers[i] = entry.type.kind == Kind::Float ? number
                    : entry.type.kind == Kind::Int          ? float(std::bit_cast<s32>(number))
                                                            : float(std::bit_cast<u32>(number) != 0);
            }
            record[entry.name.c_str()] = made(GEnv.ScriptEngine->lua(), entry.type.kind, entry.type.width, numbers);
        }
        for (size_t i = 0; i < s_listeners.size(); ++i)
            if (s_listeners[i].channel == said.channel)
                luabind::functor<void>(s_listeners[i].says)(record, ScriptEffect(said.by));
    }
}

void Reset()
{
    s_listeners.clear();
    s_said.clear();
    s_on_objects.clear();
    const auto theirs = std::exchange(s_begun, {});
    if (effects::Player* const of = player())
    {
        for (const effects::Handle effect : theirs)
            of->remove(effect);
        of->listen(effects::Ear::Script, {});
    }
}
} // namespace EffectsScript

struct EffectsScriptExport
{
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void EffectsScriptExport::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<ScriptEffect>("effect_object")
            .def("playing", &ScriptEffect::playing)
            .def("stop", &ScriptEffect::stop)
            .def("remove", &ScriptEffect::remove)
            .def("restart", &ScriptEffect::restart)
            .def("pause", &ScriptEffect::pause)
            .def("hide", &ScriptEffect::hide)
            .def("speed", &ScriptEffect::set_speed)
            .def("move", &ScriptEffect::move_to)
            .def("move", &ScriptEffect::turn_to)
            .def("move", &ScriptEffect::put)
            .def("position", &ScriptEffect::position)
            .def("count", &ScriptEffect::count)
            .def("set", &ScriptEffect::set)
            .def("tell", &ScriptEffect::tell)
            .def("save", &ScriptEffect::save)
            .def("near", &ScriptEffect::near_to)
            .def("call", &ScriptEffect::call)
            .def("call_one", &ScriptEffect::call_one)
            .def("get_of", &ScriptEffect::get_of)
            .def("set_of", &ScriptEffect::set_of)
            .def("remove_one", &ScriptEffect::remove_one)
    ];

    module(luaState, "effects")
    [
        def("play", &play_at),
        def("play", &play_towards),
        def("play", &play),
        def("play_on", &play_on),
        def("play_on", &play_on_bone),
        def("load", &load),
        def("exists", &exists),
        def("tell", &tell),
        def("listen", &listen),
        def("forget", &forget)
    ];

    module(luaState, "crowds")
    [
        def("add_place", &add_place),
        def("remove_place", &remove_place),
        def("is_taken", &is_taken),
        def("add_lane", &add_lane),
        def("lead_lane", &lead_lane),
        def("open_lane", &open_lane)
    ];
}
