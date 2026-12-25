// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "alife/ai_trace.h"

#include "base/ai_space.h"
#include "alife/alife_object_registry.h"
#include "alife/alife_simulator.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrEngine/xr_ioc_cmd.h"
#include "xrEngine/xr_object.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrScriptEngine/script_engine.hpp"

#include <atomic>
#include <memory>
#include "alife/alife_simulator_base.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "alife/xrServer_Object_Base.h"

namespace AiTrace
{
namespace
{
constexpr u32 capacity = 4u << 20; // 96 MB, held only while a trace runs
constexpr u32 file_magic = 'TIAG';
constexpr u32 file_version = 1;
constexpr float replay_step = 1.f / 60.f;
constexpr s32 replay_seed = 1;

struct Trace
{
    std::unique_ptr<Record[]> records;
    std::atomic<u32> count{}; // goes past the capacity: what is over it was dropped
    u32 start_frame{};
    u32 start_time{};
    u32 duration{};
    string_path file{};
    xr_map<u16, xr_string> names;
};
std::unique_ptr<Trace> g_trace;

struct Replay
{
    // Every object draws from sequences of its own: one for each of its updates.
    std::unique_ptr<u32[]> updates{new u32[0x10000]{}};
};
std::unique_ptr<Replay> g_replay;

s32 mix(u32 value)
{
    value = (value ^ (value >> 16)) * 0x45d9f3bu;
    value = (value ^ (value >> 16)) * 0x45d9f3bu;
    return s32(value ^ (value >> 16));
}

// An id is given to another object once its owner is gone: the first owner met keeps the name.
void collect_names(Trace& trace)
{
    const auto add = [&trace](u16 id, pcstr section, CLASS_ID class_id, pcstr name)
    {
        if (trace.names.contains(id))
            return;
        string16 class_name{};
        CLSID2TEXT(class_id, class_name);
        for (char* end = class_name + xr_strlen(class_name); end != class_name && end[-1] == ' ';)
            *--end = 0;
        string512 text;
        xr_sprintf(text, "%s|%s|%s", class_name, section, name);
        trace.names.emplace(id, text);
    };
    CObjectList& online = g_pGameLevel->Objects;
    for (u32 index = 0, count = online.o_count(); index < count; ++index)
    {
        IGameObject* object = online.o_get_by_iterator(index);
        add(object->ID(), object->cNameSect().c_str(), object->GetClassId(), object->cName().c_str());
    }
    if (!ai().get_alife())
        return;
    for (const auto& [id, object] : ai().alife().objects().objects())
        add(id, object->s_name.c_str(), object->m_tClassID, object->name_replace());
}

void save(const Trace& trace)
{
    IWriter* file = FS.w_open("$logs$", trace.file);
    if (!file)
    {
        Msg("! [ai] trace: cannot write %s", trace.file);
        return;
    }
    const u32 asked = trace.count.load(std::memory_order_relaxed);
    const u32 count = _min(asked, capacity);
    file->w_u32(file_magic);
    file->w_u32(file_version);
    file->w_u32(count);
    file->w_u32(asked - count);
    file->w_u32(u32(trace.names.size()));
    for (const auto& [id, name] : trace.names)
    {
        file->w_u16(id);
        file->w_u16(u16(name.size()));
        file->w(name.data(), name.size());
    }
    file->w(trace.records.get(), size_t(count) * sizeof(Record));
    FS.w_close(file);
    Msg("[ai] trace: %u records, %u dropped, in %s", count, asked - count, trace.file);
}

void start()
{
    Trace& trace = *g_trace;
    trace.records = std::make_unique_for_overwrite<Record[]>(capacity);
    trace.start_frame = Device.dwFrame;
    trace.start_time = Device.dwTimeGlobal;
    collect_names(trace);
    detail::g_mode = (detail::g_mode & ~detail::mode_armed) | detail::mode_trace;
}

void finish()
{
    detail::g_mode &= ~(detail::mode_trace | detail::mode_armed);
    if (!g_trace->records)
    {
        g_trace.reset();
        return;
    }
    collect_names(*g_trace);
    TaskScheduler->AddJob(JobPriority::Normal, "ai trace", [trace = std::move(g_trace)] { save(*trace); });
}

void set_replay(bool on)
{
    if (on == replaying())
        return;
    g_replay = on ? std::make_unique<Replay>() : nullptr;
    g_frame_clock_dt = on ? replay_step : 0.f;
    detail::g_mode ^= detail::mode_replay;
    on_world();
}

class CCC_TraceAll final : public IConsole_Command
{
public:
    CCC_TraceAll(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        const float seconds = float(atof(args));
        pcstr file = strchr(args, ' ');
        file = file ? file + strspn(file, " ") : "";
        if (seconds <= 0.f || !file[0] || strchr(file, ':') || strstr(file, ".."))
        {
            InvalidSyntax();
            return;
        }
        if (g_trace)
            finish();
        g_trace = std::make_unique<Trace>();
        g_trace->duration = iCeil(seconds * 1000.f);
        xr_strcpy(g_trace->file, file);
        detail::g_mode |= detail::mode_armed;
    }

    void Info(TInfo& info) override { xr_strcpy(info, "<seconds> <file in the logs folder>"); }
    void Save(IWriter*) override {}
};

class CCC_Replay final : public IConsole_Command
{
public:
    CCC_Replay(pcstr name) : IConsole_Command(name) {}

    void Execute(pcstr args) override
    {
        if (xr_strcmp(args, "0") && xr_strcmp(args, "1"))
        {
            InvalidSyntax();
            return;
        }
        set_replay(args[0] == '1');
    }

    void GetStatus(TStatus& status) override { xr_strcpy(status, replaying() ? "1" : "0"); }
    void Info(TInfo& info) override { xr_strcpy(info, "0/1"); }
    void Save(IWriter*) override {}
};
} // namespace

u8 detail::g_mode = 0;

void detail::write(Event event, u16 object, u8 aux, u32 a, u32 b, u32 c)
{
    const u32 index = g_trace->count.fetch_add(1, std::memory_order_relaxed);
    if (index >= capacity)
        return;
    g_trace->records[index] = {
        Device.dwFrame - g_trace->start_frame, Device.dwTimeGlobal - g_trace->start_time, object, event, aux, a, b, c};
}

void detail::frame()
{
    if (g_mode & mode_armed)
    {
        if (Device.dwPrecacheFrame == 0 && g_pGameLevel && g_pGameLevel->CurrentEntity())
            start();
    }
    else if (tracing() &&
        (Device.dwTimeGlobal - g_trace->start_time >= g_trace->duration ||
            g_trace->count.load(std::memory_order_relaxed) >= capacity))
    {
        finish();
    }
}

void Update::begin()
{
    if (replaying())
        Random.seed(mix(u32(mix(m_object)) + ++g_replay->updates[m_object]));
    if (tracing())
        m_start = CPU::QPC();
}

void Update::end() const
{
    const u64 ticks = CPU::QPC() - m_start;
    put(Event::Cost, m_object, u32(std::min<u64>(ticks * 1000000000ull / CPU::qpc_freq, type_max<u32>)), 0, 0, u8(m_work));
}

u32 hash(const Fvector& value)
{
    u32 result = 0;
    for (const u32 bits : std::bit_cast<std::array<u32, 3>>(value))
        result = u32(mix(result ^ bits));
    return result;
}

void on_world()
{
    if (!g_replay)
        return;
    *g_replay = {};
    Random.seed(replay_seed);
    if (GEnv.ScriptEngine && GEnv.ScriptEngine->lua())
        luaL_dostring(GEnv.ScriptEngine->lua(), "math.randomseed(1)");
}

void on_level_unload()
{
    if (tracing())
        finish();
}

void register_console()
{
    CMD1(CCC_TraceAll, "ai_trace_all");
    CMD1(CCC_Replay, "ai_replay");
}
} // namespace AiTrace
