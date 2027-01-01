#include "stdafx.h"

#include "LightAnimLibrary.h"

#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrScriptEngine/script_space.hpp"

namespace
{
constexpr u32 CHUNK_VERSION = 0x0000;
constexpr u32 CHUNK_ITEM_LIST = 0x0001;
constexpr u32 CHUNK_ITEM_COMMON = 0x0001;
constexpr u32 CHUNK_ITEM_KEYS = 0x0002;
} // namespace

ELightAnimLibrary LALib;

void CLAItem::Load(IReader& F, u16 version)
{
    R_ASSERT(F.find_chunk(CHUNK_ITEM_COMMON));
    F.r_stringZ(cName);
    const float fps = F.r_float();
    constexpr u32 most_frames = 1u << 20; // half a day
    const u32 frames = std::min(F.r_u32(), most_frames);

    KeyMap keys;
    R_ASSERT(F.find_chunk(CHUNK_ITEM_KEYS));
    for (size_t count = F.fits(F.r_u32(), 2 * sizeof(u32)); count; --count)
    {
        const int frame = F.r_u32();
        const u32 color = F.r_u32();
        keys[frame] = version ? color : subst_alpha(bgr2rgb(color), color_get_A(color));
    }
    Bake(fps, frames, keys);
}

void CLAItem::Bake(float fps, u32 frames, const KeyMap& keys)
{
    m_fps = fps > 0.f ? fps : usual_fps;
    m_frames.assign(std::max(frames, 1u), Frame{});
    if (keys.empty())
        return;

    auto next = keys.begin();
    for (int frame = 0; frame < int(m_frames.size()); ++frame)
    {
        while (next != keys.end() && next->first <= frame)
            ++next;
        const auto& [from, color] = next == keys.begin() ? *next : *std::prev(next);
        if (from == frame || next == keys.begin() || next == keys.end())
            m_frames[frame].color = color;
        else
            m_frames[frame].color =
                Fcolor().lerp(color, next->second, float(frame - from) / float(next->first - from)).get();
    }

    for (int frame = 0; frame < int(m_frames.size()); ++frame)
    {
        const bool jumps = frame + 1 == int(m_frames.size()) || (keys.contains(frame) && keys.contains(frame + 1));
        m_frames[frame].next = m_frames[jumps ? frame : frame + 1].color;
    }

    m_steady.set(0.f, 0.f, 0.f, 0.f);
    for (const Frame& frame : m_frames)
    {
        const Fcolor color(frame.color);
        m_steady.set(m_steady.r + color.r, m_steady.g + color.g, m_steady.b + color.b, m_steady.a + color.a);
    }
    const float share = 1.f / float(m_frames.size());
    m_steady.set(m_steady.r * share, m_steady.g * share, m_steady.b * share, m_steady.a * share);
}

float CLAItem::FrameAt(float seconds) const { return fmodf(std::max(seconds, 0.f), Length_sec()) * m_fps; }

Fcolor CLAItem::Blend(float frame) const
{
    const size_t whole = std::min(size_t(std::max(frame, 0.f)), m_frames.size() - 1);
    const Frame& at = m_frames[whole];
    return Fcolor().lerp(at.color, at.next, std::clamp(frame - float(whole), 0.f, 1.f));
}

u32 CLAItem::Bytes(float frame) const
{
    const Fcolor color = Blend(frame);
    const auto byte = [](float share) { return u32(share * 255.f + 0.5f); };
    return color_rgba(byte(color.r), byte(color.g), byte(color.b), byte(color.a));
}

void ELightAnimLibrary::OnCreate()
{
    string_path fn;
    FS.update_path(fn, _game_data_, "lanims.xr");
    IReader* fs = FS.r_open(fn);
    if (!fs)
        return;

    const u16 version = fs->find_chunk(CHUNK_VERSION) ? fs->r_u16() : 0;
    if (IReader* list = fs->open_chunk(CHUNK_ITEM_LIST))
    {
        for (u32 id = 0; IReader* item = list->open_chunk(id); ++id)
        {
            m_items.emplace_back().Load(*item, version);
            item->close();
        }
        list->close();
    }
    FS.r_close(fs);
}

const CLAItem* ELightAnimLibrary::FindItem(pcstr name) const
{
    if (!name || !name[0])
        return nullptr;
    const auto found = std::ranges::find_if(m_items, [&](const CLAItem& item) { return item.cName == name; });
    return found != m_items.end() ? &*found : nullptr;
}

struct lanim_wrapper
{
    const CLAItem* item = nullptr;

public:
    lanim_wrapper(pcstr name)
    {
        load(name);
    }

    void load(pcstr name)
    {
        item = LALib.FindItem(name);
        // Loud, but ignorable: the assert names the bad anim, the guards below keep us alive
        R_ASSERT3(item, "Can't find color anim:", name);
    }

    u32 length() const
    {
        R_ASSERT1_CURE(item, { return 0; });
        return item->Length_ms();
    }

    Fcolor calculate(float T) const
    {
        R_ASSERT1_CURE(item, { return Fcolor(0.f, 0.f, 0.f, 0.f); });
        return item->Calculate(T);
    }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

void lanim_wrapper::script_register(lua_State* luaState)
{
    using namespace luabind;

    module(luaState)
    [
        class_<lanim_wrapper>("color_animator")
            .def(constructor<pcstr>())
            .def("load", &lanim_wrapper::load)
            .def("calculate", &lanim_wrapper::calculate)
            .def("length", &lanim_wrapper::length)
    ];
}
