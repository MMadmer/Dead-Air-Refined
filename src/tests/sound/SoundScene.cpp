// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/xrCore.h"

#include "SoundScene.h"

#include "Include/xrAPI/xrAPI.h"
#include "Common/LevelStructure.hpp"
#include "xrCDB/xrCDB.h"
#include "xrCore/FTimer.h"
#include "xrCore/_fbox.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrSound/Sound.h"
#include "xrSound/SoundEvent.h"

#include <fstream>
#include <numbers>
#include <sstream>
#include <thread>

namespace sound_check
{
namespace
{
xr_unique_ptr<CInifile> read(const char* path)
{
    std::ifstream file(path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    std::string whole = std::move(text).str();
    if (!file || whole.empty())
        return nullptr;
    IReader reader(whole.data(), whole.size());
    return xr_make_unique<CInifile>(&reader);
}

// Of the game's tables, when they are not the installed game's.
std::string tables;

// The words the mix and the kinds of the sounds go by: the scene's own, or the game's when it asks for them.
bool read_tables(CSoundManager& manager, const CInifile& scene)
{
    if (READ_IF_EXISTS(&scene, r_bool, "scene", "game_tables", false))
        return read_game_tables(manager);
    manager.ReadTables(scene, scene);
    return true;
}

float number(const CInifile& ini, pcstr section, pcstr key, float otherwise)
{
    return ini.line_exist(section, key) ? ini.r_float(section, key) : otherwise;
}

Fvector vector(const CInifile& ini, pcstr section, pcstr key, const Fvector& otherwise)
{
    return ini.line_exist(section, key) ? ini.r_fvector3(section, key) : otherwise;
}

xr_vector<shared_str> sections(const CInifile& ini, pcstr kind)
{
    xr_vector<shared_str> names;
    for (const CInifile::Sect* section : ini.sections())
        if (const std::string_view name = section->Name.c_str(); name == kind || name.starts_with(std::string(kind) + '.'))
            names.push_back(section->Name);
    return names;
}

// Whoever plays what is somebody's: the sound engine knows an owner by a name the game gives him.
int somebody;

struct Playing
{
    struct Next
    {
        float when{};
        xr_string file;
    };
    ref_sound sound;
    float from{}, again{ flt_max }, to{ flt_max }, delay{}, volume{ 1.f }, speed{ 1.f }, seek{ -1.f };
    Fvector position{}, velocity{};
    u32 flags{};
    Fvector2 range{};
    float size{ -1.f };
    SoundPart part;
    xr_vector<Next> after; // the first of them last
    bool deferred{}, started{}, repeated{}, stopped{};
    IGameObject* owner{};
};

xr_vector<Playing> sounds(const CInifile& ini)
{
    xr_vector<Playing> all;
    for (const shared_str& name : sections(ini, "sound"))
    {
        pcstr s = name.c_str();
        Playing one;
        one.from = number(ini, s, "start", 0.f);
        one.again = number(ini, s, "again", flt_max);
        one.to = number(ini, s, "stop", flt_max);
        one.delay = number(ini, s, "delay", 0.f);
        one.volume = number(ini, s, "volume", 1.f);
        one.speed = number(ini, s, "speed", 1.f);
        one.seek = number(ini, s, "from", -1.f);
        one.position = vector(ini, s, "position", {});
        one.velocity = vector(ini, s, "velocity", {});
        if (ini.line_exist(s, "range"))
            one.range = ini.r_fvector2(s, "range");
        one.size = number(ini, s, "size", -1.f);
        if (ini.line_exist(s, "part"))
        {
            const Fvector2 part = ini.r_fvector2(s, "part");
            one.part = { part.x, part.y };
        }
        one.flags = (READ_IF_EXISTS(&ini, r_bool, s, "looped", false) ? sm_Looped : 0) |
            (READ_IF_EXISTS(&ini, r_bool, s, "flat", !ini.line_exist(s, "position")) ? sm_2D : 0) |
            (READ_IF_EXISTS(&ini, r_bool, s, "open_air", false) ? sm_OpenAir : 0) |
            (READ_IF_EXISTS(&ini, r_bool, s, "point", false) ? sm_Point : 0);
        one.deferred = READ_IF_EXISTS(&ini, r_bool, s, "fades", false);
        pcstr after = READ_IF_EXISTS(&ini, r_string, s, "after", "");
        for (int i = _GetItemCount(after) - 2; i >= 0; i -= 2)
        {
            string_path when, file;
            one.after.push_back({ float(atof(_GetItem(after, i, when))), _GetItem(after, i + 1, file) });
        }
        if (READ_IF_EXISTS(&ini, r_bool, s, "owned", false))
            one.owner = reinterpret_cast<IGameObject*>(&somebody);
        const esound_type type = READ_IF_EXISTS(&ini, r_bool, s, "music", false) ? st_Music : st_Effect;

        const u32 count = u32(number(ini, s, "count", 1.f));
        const float radius = number(ini, s, "radius", 10.f);
        for (u32 i = 0; i < count; ++i)
        {
            Playing& copy = all.emplace_back(one);
            copy.sound.create(ini.r_string(s, "file"), type, sg_SourceType);
            if (ini.line_exist(s, "bus"))
                copy.sound.set_bus(ini.r_string(s, "bus"));
            if (ini.line_exist(s, "rule"))
                copy.sound.set_rule(ini.r_string(s, "rule"));
            if (ini.line_exist(s, "tail"))
                copy.sound.attach_tail(ini.r_string(s, "tail"));
            const float angle = float(i) / float(count) * 2.f * std::numbers::pi_v<float>;
            if (count > 1)
                copy.position.add(Fvector{ std::sin(angle) * radius, 0.f, std::cos(angle) * radius });
        }
    }
    return all;
}

void follow(Playing& one, float now)
{
    if (!one.sound._handle())
        return;
    const Fvector at = Fvector(one.velocity).mul(now - one.from).add(one.position);
    if (!one.started && now >= one.from)
    {
        one.started = true;
        if (one.part.length > 0.f)
        {
            Fvector from = at;
            one.sound.play_no_feedback(
                one.owner, one.flags, one.delay, &from, &one.volume, &one.speed, nullptr, 1.f, one.part);
            return;
        }
        one.sound.play_at_pos(one.owner, at, one.flags, one.delay);
        one.sound.set_volume(one.volume);
        one.sound.set_frequency(one.speed);
        if (one.range.y > 0.f)
            one.sound.set_range(one.range.x, one.range.y);
        if (one.size >= 0.f)
            one.sound.set_size(one.size);
        if (one.seek >= 0.f)
            one.sound.set_time(one.seek);
    }
    if (now >= one.again && !std::exchange(one.repeated, true))
        one.sound.play_at_pos(one.owner, at, one.flags, one.delay);
    for (; !one.after.empty() && now >= one.after.back().when; one.after.pop_back())
        one.sound.attach_tail(one.after.back().file.c_str());
    if (!one.started || !one.sound._feedback())
        return;
    one.sound.set_position(at);
    if (!one.stopped && now >= one.to)
    {
        one.stopped = true;
        one.deferred ? one.sound.stop_deferred() : one.sound.stop();
    }
}

// A thing with a sound event: what it tells the event of itself, by the time.
struct Machine
{
    struct Told
    {
        u32 number;
        xr_vector<Fvector2> values; // when, how much; straight in between
    };
    struct Moment
    {
        float when;
        u32 moment;
    };
    SoundEvent event;
    xr_vector<Told> told;
    xr_vector<Moment> moments;
    Fvector position{}, velocity{};
    float from{}, to{ flt_max };
    bool deferred{}, started{}, stopped{};

    Machine(const CInifile& ini, const shared_str& name)
    {
        pcstr s = name.c_str();
        string_path path;
        FS.update_path(path, "$game_sounds$", ini.r_string(s, "file"));
        SoundEvent::Form form;
        if (!XMS::Assets::ReadSoundEvent(path, form))
            return;
        event.create(form);
        event.set_volume(number(ini, s, "volume", 1.f));
        if (ini.line_exist(s, "size"))
            event.set_size(ini.r_float(s, "size"));
        from = number(ini, s, "start", 0.f);
        to = number(ini, s, "stop", flt_max);
        deferred = READ_IF_EXISTS(&ini, r_bool, s, "fades", false);
        position = vector(ini, s, "position", {});
        velocity = vector(ini, s, "velocity", {});

        constexpr std::string_view of_number = "number.", of_moment = "moment.";
        for (const CInifile::Item& item : ini.r_section(s).Data)
        {
            if (!item.second)
                continue;
            const std::string_view key = item.first.c_str();
            xr_vector<float> values;
            string64 value;
            for (int i = 0, count = _GetItemCount(item.second.c_str()); i < count; ++i)
                values.push_back(float(atof(_GetItem(item.second.c_str(), i, value))));
            if (key.starts_with(of_number))
            {
                Told& one = told.emplace_back();
                one.number = event.number(key.data() + of_number.size());
                for (size_t i = 0; i + 1 < values.size(); i += 2)
                    one.values.push_back({ values[i], values[i + 1] });
            }
            else if (key.starts_with(of_moment))
                for (const float when : values)
                    moments.push_back({ when, event.moment(key.data() + of_moment.size()) });
        }
        std::ranges::stable_sort(moments, {}, &Moment::when);
    }

    void follow(float now)
    {
        for (const Told& one : told)
            if (!one.values.empty())
                event.set(one.number, by_time(one.values, now));
        const Fvector at = Fvector(velocity).mul(now - from).add(position);
        if (now >= from && !std::exchange(started, true))
            event.start(nullptr, at);
        if (now >= to && !std::exchange(stopped, true))
            event.stop(deferred);
        while (!moments.empty() && now >= moments.front().when)
        {
            event.play(moments.front().moment, nullptr, at);
            moments.erase(moments.begin());
        }
        event.each([&at](const ref_sound& sound) {
            if (sound._feedback())
                sound.set_position(at);
        });
    }

    static float by_time(const xr_vector<Fvector2>& values, float now)
    {
        const auto next = std::ranges::find_if(values, [now](const Fvector2& one) { return one.x > now; });
        if (next == values.begin() || next == values.end())
            return next == values.end() ? values.back().y : next->y;
        const Fvector2 &a = *(next - 1), &b = *next;
        return a.y + (b.y - a.y) * (now - a.x) / (b.x - a.x);
    }
};

// The music of the menu and of the loading screens.
struct Music
{
    SoundMusicList list;
    float from{}, to{ flt_max };
    bool started{}, stopped{};

    explicit Music(const CInifile& ini)
    {
        if (!ini.section_exist("music"))
            return;
        pcstr tracks = ini.r_string("music", "tracks");
        for (int i = 0, count = _GetItemCount(tracks); i < count; ++i)
        {
            string_path name;
            list.tracks.push_back({ _GetItem(tracks, i, name) });
        }
        list.next_track = READ_IF_EXISTS(&ini, r_bool, "music", "next_track", false);
        list.in_order = true;
        from = number(ini, "music", "start", 0.f);
        to = number(ini, "music", "stop", flt_max);
    }

    void follow(float now)
    {
        if (!list.tracks.empty() && now >= from && !std::exchange(started, true))
            GEnv.Sound->play_music(this, list);
        if (now >= to && !std::exchange(stopped, true))
            GEnv.Sound->stop_music(this);
    }
};

// What the walls of the scene are made of, one after another from the first number on.
void make_materials(const CInifile& ini)
{
    GMLib.Unload();
    for (const shared_str& name : sections(ini, "material"))
    {
        SGameMtl material;
        material.m_Name = name;
        const Fvector swallowed = vector(ini, name.c_str(), "absorption", { .1f, .1f, .1f });
        const Fvector passed = vector(ini, name.c_str(), "transmission", { 0.f, 0.f, 0.f });
        material.Acoustics = { { swallowed.x, swallowed.y, swallowed.z },
            number(ini, name.c_str(), "scattering", .1f), { passed.x, passed.y, passed.z } };
        GMLib.Append(material);
    }
}

u16 material_of(const CInifile& ini, pcstr section)
{
    if (!ini.line_exist(section, "material"))
        return u16(GMLib.CountMaterial());
    string256 name;
    return GMLib.GetMaterialIdx(strconcat(name, "material.", ini.r_string(section, "material")));
}

// Boxes of solid matter.
xr_unique_ptr<CDB::MODEL> walls(const CInifile& ini)
{
    CDB::Collector faces;
    for (const shared_str& name : sections(ini, "wall"))
    {
        const Fvector lo = ini.r_fvector3(name, "from"), hi = ini.r_fvector3(name, "to");
        const auto corner = [&](u32 i) {
            return Fvector{ i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z };
        };
        const u32 material = material_of(ini, name.c_str());
        constexpr u32 sides[6][4] = { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 },
            { 1, 3, 7, 5 } };
        for (const auto& side : sides)
        {
            faces.add_face_packed_D(corner(side[0]), corner(side[1]), corner(side[2]), material);
            faces.add_face_packed_D(corner(side[0]), corner(side[2]), corner(side[3]), material);
        }
    }
    if (!faces.getTS())
        return nullptr;
    auto model = xr_make_unique<CDB::MODEL>();
    model->build(faces.getV(), u32(faces.getVS()), faces.getT(), u32(faces.getTS()));
    return model;
}

// The walls of a level of the game as it is loaded, with the game's materials.
xr_unique_ptr<CDB::MODEL> level_walls(pcstr level)
{
    string_path name;
    IReader* file = FS.r_open("$game_levels$", strconcat(name, level, "\\level.cform"));
    if (!file)
    {
        Msg("! there is no level '%s'", level);
        return nullptr;
    }
    // Without the pairs of materials: their marks are the renderer's.
    GMLib.Unload();
    xr_map<u32, u16> materials;
    if (IReader* library = FS.r_open("$game_data$", GAMEMTL_FILENAME))
    {
        u32 count;
        if (IReader* all = library->open_chunk(GAMEMTLS_CHUNK_MTLS))
        {
            for (IReader* one = all->open_chunk_iterator(count); one; one = all->open_chunk_iterator(count, one))
            {
                SGameMtl material;
                material.Load(*one);
                materials.emplace(material.GetID(), u16(GMLib.CountMaterial()));
                GMLib.Append(material);
            }
            all->close();
        }
        FS.r_close(library);
    }
    hdrCFORM header;
    file->r(&header, sizeof(header));
    const auto* corners = static_cast<const Fvector*>(file->pointer());
    const auto* triangles = reinterpret_cast<const CDB::TRI*>(corners + header.vertcount);
    xr_vector<Fvector> verts(corners, corners + header.vertcount);
    xr_vector<CDB::TRI> faces(triangles, triangles + header.facecount);
    FS.r_close(file);
    for (CDB::TRI& face : faces)
    {
        const auto known = materials.find(face.face.material);
        face.face.material = known != materials.end() ? known->second : u16(GAMEMTL_NONE_IDX);
    }
    auto model = xr_make_unique<CDB::MODEL>();
    model->build(verts.data(), u32(verts.size()), faces.data(), u32(faces.size()));
    return model;
}

// Doors: a box that is shut for a while.
struct Door
{
    SoundObstacle obstacle;
    float from{}, to{};
};

xr_vector<Door> doors(const CInifile& ini)
{
    xr_vector<Door> all;
    for (const shared_str& name : sections(ini, "door"))
    {
        const Fvector lo = ini.r_fvector3(name, "from"), hi = ini.r_fvector3(name, "to");
        Door& door = all.emplace_back();
        door.obstacle.thing = u32(all.size());
        door.obstacle.box.m_rotate.identity();
        door.obstacle.box.m_translate.add(lo, hi).mul(.5f);
        door.obstacle.box.m_halfsize.sub(hi, lo).mul(.5f);
        door.obstacle.material = material_of(ini, name.c_str());
        const Fvector2 shut = ini.r_fvector2(name, "shut");
        door.from = shut.x;
        door.to = shut.y;
    }
    return all;
}

u32 range_of(pcstr name)
{
    constexpr pcstr ranges[] = { "auto", "headphones", "speakers", "night" };
    for (u32 i = 0; i < std::size(ranges); ++i)
        if (!xr_strcmp(name, ranges[i]))
            return i;
    Msg("! '%s' is no range: auto, headphones, speakers or night", name);
    return 0;
}

// What happens in a scene, frame by frame, whatever makes the time go by.
class Performance
{
    Flags32 m_flags{ psSoundFlags };
    int m_voices{ psSoundTargets };
    u32 m_range{ psSoundRange };
    xr_unique_ptr<CDB::MODEL> m_walls;
    xr_vector<Door> m_doors;
    xr_vector<Playing> m_sounds;
    xr_vector<xr_unique_ptr<Machine>> m_machines;
    Music m_music;
    Fvector m_from{}, m_velocity{}, m_ahead{};
    float m_turn{}, m_step{};
    Fvector2 m_hitch{ flt_max, 0.f }, m_pause{ flt_max, flt_max };
    bool m_stalled{};

public:
    float seconds{}, now{}, took{}; // the last frame
    Fvector listener{}, facing{};

    explicit Performance(const CInifile& ini) : m_music(ini)
    {
        if (ini.line_exist("scene", "level"))
            m_walls = level_walls(ini.r_string("scene", "level"));
        else
        {
            make_materials(ini);
            m_walls = walls(ini);
        }
        m_doors = doors(ini);
        ::Random.seed(1);
        psSoundFlags.set(ss_EFX, READ_IF_EXISTS(&ini, r_bool, "scene", "room", false));
        psSoundTargets = int(number(ini, "scene", "voices", float(psSoundTargets)));
        psSoundRange = range_of(READ_IF_EXISTS(&ini, r_string, "scene", "range", "auto"));
        GEnv.Sound->set_owners({[](const IGameObject* object) { return object ? ObjectHandle{0} : ObjectHandle{}; },
            [](ObjectHandle) { return true; }});
        DefaultSoundScene = GEnv.Sound->create_scene();
        GEnv.Sound->set_air(15.f, .6f, vector(ini, "scene", "wind", {}));
        if (m_walls)
        {
            Fbox bounds;
            bounds.set(Fvector{ -1000.f, -1000.f, -1000.f }, Fvector{ 1000.f, 1000.f, 1000.f });
            DefaultSoundScene->set_geometry_occ(m_walls.get(), bounds);
        }
        m_from = vector(ini, "listener", "position", {});
        m_velocity = vector(ini, "listener", "velocity", {});
        m_ahead = vector(ini, "listener", "direction", { 0.f, 0.f, 1.f });
        m_ahead.normalize();
        m_turn = number(ini, "listener", "turn", 0.f);
        seconds = number(ini, "scene", "seconds", 2.f);
        took = m_step = number(ini, "scene", "step", 1.f / 60.f);
        if (ini.line_exist("scene", "hitch"))
            m_hitch = ini.r_fvector2("scene", "hitch");
        if (ini.line_exist("scene", "pause"))
            m_pause = ini.r_fvector2("scene", "pause");
        m_sounds = sounds(ini);
        for (const shared_str& name : sections(ini, "event"))
            m_machines.push_back(xr_make_unique<Machine>(ini, name));
    }

    ~Performance()
    {
        hold_sounds(false);
        m_sounds.clear();
        m_machines.clear();
        GEnv.Sound->destroy_scene(DefaultSoundScene);
        GMLib.Unload();
        psSoundFlags = m_flags;
        psSoundTargets = m_voices;
        psSoundRange = m_range;
    }

    static void hold_sounds(bool still)
    {
        pauseMngr& pauses = g_pauseMngr();
        if (still == pauses.HoldsSounds())
            return;
        pauses.Say(still ? pauseMngr::Word::Stop : pauseMngr::Word::None, false, true, "scene");
        GEnv.Sound->follow_pauses();
    }

    void act()
    {
        if (!m_doors.empty())
        {
            xr_vector<SoundObstacle> shut;
            for (const Door& door : m_doors)
                if (now >= door.from && now < door.to)
                    shut.push_back(door.obstacle);
            DefaultSoundScene->set_obstacles(shut, listener, 1000.f);
        }
        for (Playing& one : m_sounds)
            follow(one, now);
        for (const auto& machine : m_machines)
            machine->follow(now);
        m_music.follow(now);
        hold_sounds(now >= m_pause.x && now < m_pause.y);
        Fmatrix heading;
        heading.rotateY(deg2rad(m_turn * now));
        heading.transform_dir(facing, m_ahead);
        listener = Fvector(m_velocity).mul(now).add(m_from);
    }

    void advance()
    {
        took = m_step;
        if (!m_stalled && now >= m_hitch.x)
        {
            m_stalled = true;
            took = m_hitch.y;
        }
        now += took;
    }
};

u32 output_channels(const std::string& name)
{
    constexpr std::pair<pcstr, u32> outputs[] = {
        { "headphones", 0 }, { "stereo", 2 }, { "quad", 4 }, { "5.1", 6 }, { "7.1", 8 } };
    const auto it = std::ranges::find_if(outputs, [&name](const auto& o) { return name == o.first; });
    if (it != std::end(outputs))
        return it->second;
    Msg("! '%s' is no output: headphones, stereo, quad, 5.1 or 7.1", name.c_str());
    return 2;
}

struct Range
{
    float from{}, to{}, least{}, most{};
    int channel{ -1 };
};

// from, to, channel | all, least, most
bool range(pcstr value, unsigned channels, Range& r)
{
    string64 channel{};
    if (scan(value, r.from, " ,", r.to, " , ", until(",", channel), ',', r.least, " ,", r.most) != 5)
        return false;
    _Trim(channel);
    if (!xr_strcmp(channel, "all"))
        return true;
    const auto& names = speakers(channels);
    // A value read from an ini has lost its spaces.
    const auto it = std::ranges::find_if(names, [&channel](Speaker s) {
        std::string name = speaker_name(s);
        std::erase(name, ' ');
        return name == channel;
    });
    r.channel = int(it - names.begin());
    return it != names.end();
}
} // namespace

void use_sounds_of(const char* folder)
{
    if (!FS.path_exist("$game_sounds$"))
        FS.append_path("$game_sounds$", folder, nullptr, false);
    if (!FS.path_exist("$level$"))
        FS.append_path("$level$", folder, "level", false);
}

void use_tables_of(const char* folder) { tables = folder; }

bool read_game_tables(CSoundManager& manager)
{
    if (tables.empty() && FS.path_exist("$game_config$"))
    {
        manager.ReadTables();
        return true;
    }
    const auto mix = read((tables + "/dead_air_x64_sound_mix.ltx").c_str());
    const auto rules = read((tables + "/dead_air_x64_sound_rules.ltx").c_str());
    if (!mix || !rules)
    {
        Msg("! the tables of the sound are not in '%s'", tables.c_str());
        return false;
    }
    manager.ReadTables(*mix, *rules);
    return true;
}

bool play(const char* scene, Recording& recording, Cost& cost, const std::string& output)
{
    const auto ini = read(scene);
    if (!ini)
        return false;
    SoundOffline to;
    to.rate = u32(number(*ini, "scene", "rate", 48000.f));
    to.speakers = output_channels(
        output.empty() ? std::string(READ_IF_EXISTS(ini, r_string, "scene", "output", "stereo")) : output);
    recording = { to.rate, to.speakers ? to.speakers : 2u };
    cost = {};

    CSoundManager manager;
    if (!read_tables(manager, *ini))
        return false;
    manager.CreateOffline(to);
    const bool ready = manager.IsSoundEnabled();
    if (ready)
    {
        Performance performance(*ini);
        const size_t frames = size_t(double(performance.seconds) * to.rate);
        recording.samples.resize(frames * recording.channels);
        CTimer timer;
        u64 rays = 0;
        for (size_t mixed = 0; mixed < frames;)
        {
            performance.act();
            timer.Start();
            manager.StepOffline(performance.listener, performance.facing, { 0.f, 1.f, 0.f }, performance.took);
            const double engine_ms = timer.GetElapsed_sec() * 1000.;
            cost.engine_ms += engine_ms;
            if (performance.now > .5f)
                cost.longest_ms = std::max(cost.longest_ms, engine_ms);

            performance.advance();
            const size_t next = std::min(size_t(double(performance.now) * to.rate), frames);
            timer.Start();
            manager.MixOffline(recording.samples.data() + mixed * recording.channels, u32(next - mixed));
            cost.mixer_ms += timer.GetElapsed_sec() * 1000.;
            mixed = next;

            CSound_stats stats;
            GEnv.Sound->statistic(&stats, nullptr);
            cost.voices = std::max(cost.voices, stats._rendered);
            rays += stats._rays;
        }
        cost.engine_ms /= performance.seconds;
        cost.mixer_ms /= performance.seconds;
        cost.rays = unsigned(float(rays) / performance.seconds);
    }
    manager.Destroy();
    return ready;
}

bool listen(const char* scene, CSound_stats& stats)
{
    const auto ini = read(scene);
    if (!ini)
        return false;
    CSoundManager manager;
    if (!read_tables(manager, *ini))
        return false;
    manager.CreateAloud();
    const bool ready = manager.IsSoundEnabled();
    if (ready)
    {
        Performance performance(*ini);
        CTimer timer;
        timer.Start();
        while (performance.now < performance.seconds)
        {
            performance.act();
            GEnv.Sound->listen(performance.listener, performance.facing, { 0.f, 1.f, 0.f });
            GEnv.Sound->update();
            performance.advance();
            if (const float early = performance.now - timer.GetElapsed_sec(); early > 0.f)
                std::this_thread::sleep_for(std::chrono::duration<float>(early));
        }
        GEnv.Sound->statistic(&stats, nullptr);
    }
    manager.Destroy();
    return ready;
}

std::vector<std::string> unmet(const char* scene, const Recording& recording, const Measurement& m)
{
    std::vector<std::string> lines;
    const auto ini = read(scene);
    if (!ini || !ini->section_exist("expect"))
        return { "the scene expects nothing" };

    const auto fail = [&lines](pcstr key, pcstr format, auto... values) {
        string256 text;
        xr_sprintf(text, format, values...);
        lines.push_back(std::string(key) + ": " + text);
    };
    const auto near_to = [&fail](pcstr key, const Fvector2& wanted, double found) {
        if (std::abs(found - wanted.x) > wanted.y)
            fail(key, "%.3f, expected %.3f within %.3f", found, wanted.x, wanted.y);
    };
    const auto within = [&fail](pcstr key, const Range& r, float found) {
        if (found < r.least || found > r.most)
            fail(key, "%.2f, expected %.2f to %.2f", found, r.least, r.most);
    };

    const auto two = [](pcstr text, Fvector2& pair) {
        char* end;
        pair.x = std::strtof(text, &end);
        end += std::strspn(end, " ,");
        text = end;
        pair.y = std::strtof(text, &end);
        return end != text;
    };

    for (const auto& [key, value] : ini->r_section("expect").Data)
    {
        // Several of a kind are told apart by what follows the point.
        const xr_string kind(key.c_str(), std::strcspn(key.c_str(), "."));
        Range r;
        Fvector2 pair;
        if (kind == "loudness" && two(value.c_str(), pair))
            within(key.c_str(), Range{ .least = pair.x, .most = pair.y }, float(m.loudness));
        else if (kind == "peak_below")
        {
            if (m.true_peak > atof(value.c_str()))
                fail(key.c_str(), "%.2f, expected below %s", m.true_peak, value.c_str());
        }
        else if (kind == "starts")
        {
            if (m.onsets.size() != size_t(atoi(value.c_str())))
                fail(key.c_str(), "%zu, expected %s", m.onsets.size(), value.c_str());
        }
        else if (kind == "start" && two(value.c_str(), pair))
        {
            // The nearest one.
            double nearest = -1.;
            for (const double time : m.onsets)
                if (nearest < 0. || std::abs(time - pair.x) < std::abs(nearest - pair.x))
                    nearest = time;
            near_to(key.c_str(), pair, nearest);
        }
        else if (kind == "level" && range(value.c_str(), recording.channels, r))
            within(key.c_str(), r, level(recording, r.from, r.to, r.channel));
        else if (kind == "balance" && range(value.c_str(), recording.channels, r))
            // Of the first two channels, whatever it names: how much louder the left is.
            within(key.c_str(), r, level(recording, r.from, r.to, 0) - level(recording, r.from, r.to, 1));
        else if (kind == "pitch" && range(value.c_str(), recording.channels, r))
            within(key.c_str(), r, pitch(recording, r.from, r.to, r.channel));
        else if (kind == "step" && range(value.c_str(), recording.channels, r))
            within(key.c_str(), r, largest_step(recording, r.from, r.to));
        else
            fail(key.c_str(), "'%s' is no expectation", value.c_str());
    }
    return lines;
}
} // namespace sound_check
