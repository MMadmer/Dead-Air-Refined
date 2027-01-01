// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"

#include "xms_level_things.h"
#include "xms_core.h"
#include "xrCore/DiskFiles.h"
#include "xrCore/Tuning.h"
#include "xrNet/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace XMS
{
namespace
{
// A module is content from anywhere: what a file may ask for is capped before it is believed.
constexpr long max_bytes = 4l << 20;
// per file: one module's file never takes the room of another's
constexpr size_t max_things = 4096;
constexpr size_t max_lines = 32;
constexpr size_t max_name = 260;
// `[things] version`: a file without it is version 1. A newer file is refused whole, by name; an
// older one goes through the steps of the versions after it (none yet: 1 is the only one).
constexpr int things_version = 1;

// configs\engine\module_things.ltx: what a thing is where its block is silent, and how far
// what the block says may go.
struct ThingBox
{
    Fvector2 size;

    void Read(const Tuning::Section& in) { in(size, "size", EPS, flt_max); }
};
const Tuning::Table<ThingBox> g_thing_box{"engine_module_box"};

struct ThingSound
{
    Fvector2 volume, frequency;

    void Read(const Tuning::Section& in)
    {
        in(volume, "volume", 0.f, flt_max);
        in(frequency, "frequency", EPS, flt_max);
    }
};
const Tuning::Table<ThingSound> g_thing_sound{"engine_module_sound"};

struct ThingLight
{
    Fvector direction;
    float range, cone, fire_size;
    Fvector2 range_limits, cone_limits, fire_size_limits, colour_limits;

    void Read(const Tuning::Section& in)
    {
        in(direction, "direction");
        in(range, "range");
        in(range_limits, "range_limits", EPS, flt_max);
        in(cone, "cone");
        in(cone_limits, "cone_limits", EPS, PI);
        in(fire_size, "fire_size");
        in(fire_size_limits, "fire_size_limits", EPS, flt_max);
        in(colour_limits, "colour_limits", 0.f, flt_max);
    }
};
const Tuning::Table<ThingLight> g_thing_light{"engine_module_light"};

struct ThingSurroundings
{
    float radius;
    Fvector2 radius_limits;

    void Read(const Tuning::Section& in)
    {
        in(radius, "radius");
        in(radius_limits, "radius_limits", EPS, flt_max);
    }
};
const Tuning::Table<ThingSurroundings> g_thing_surroundings{"engine_module_surroundings"};

struct ThingGlow
{
    float radius;
    Fvector2 radius_limits, fixed_limits, colour_limits;

    void Read(const Tuning::Section& in)
    {
        in(radius, "radius");
        in(radius_limits, "radius_limits", EPS, flt_max);
        in(fixed_limits, "fixed_limits", EPS, flt_max);
        in(colour_limits, "colour_limits", 0.f, flt_max);
    }
};
const Tuning::Table<ThingGlow> g_thing_glow{"engine_module_glow"};

struct ThingFog
{
    u32 fogs, occluders, emitters;

    void Read(const Tuning::Section& in)
    {
        in(fogs, "fogs");
        in(occluders, "occluders");
        in(emitters, "emitters");
    }
};
const Tuning::Table<ThingFog> g_thing_fog{"engine_module_fog"};

struct ThingModel
{
    Fvector2 scale, speed;

    void Read(const Tuning::Section& in)
    {
        in(scale, "scale", EPS, flt_max);
        in(speed, "speed", 0.f, flt_max);
    }
};
const Tuning::Table<ThingModel> g_thing_model{"engine_module_model"};

struct ThingCamera
{
    float fov;
    Fvector2 fov_limits;

    void Read(const Tuning::Section& in)
    {
        in(fov, "fov");
        in(fov_limits, "fov_limits", 1.f, 179.f);
    }
};
const Tuning::Table<ThingCamera> g_thing_camera{"engine_module_camera"};

struct ThingTrodden
{
    Fvector2 radius;
    float longest;

    void Read(const Tuning::Section& in)
    {
        in(radius, "radius", EPS, flt_max);
        in(longest, "longest");
    }
};
const Tuning::Table<ThingTrodden> g_thing_trodden{"engine_module_trodden"};

struct ThingLink
{
    Fvector2 cost;

    void Read(const Tuning::Section& in) { in(cost, "cost", EPS, flt_max); }
};
const Tuning::Table<ThingLink> g_thing_link{"engine_module_link"};

void keep_within(float& value, const Fvector2& limits) { clamp(value, limits.x, limits.y); }
void keep_within(Fvector& value, const Fvector2& limits)
{
    for (float* part : {&value.x, &value.y, &value.z})
        keep_within(*part, limits);
}

struct Block
{
    xr_string kind;
    xr_string name;
    xr_vector<std::pair<xr_string, xr_string>> lines;

    pcstr value(pcstr key) const
    {
        for (const auto& line : lines)
            if (line.first == key)
                return line.second.c_str();
        return nullptr;
    }
};

// `[kind:name]` blocks of `key = value` lines; `;` starts a comment. At most `max_things`
// blocks are read, and one more that says there were more; a block keeps its first lines.
void parse_blocks(const xr_vector<u8>& raw, xr_vector<Block>& out)
{
    const char* at = reinterpret_cast<const char*>(raw.data());
    const char* const end = at + raw.size();
    while (at < end)
    {
        const char* eol = static_cast<const char*>(memchr(at, '\n', size_t(end - at)));
        if (!eol)
            eol = end;
        const char* stop = static_cast<const char*>(memchr(at, ';', size_t(eol - at)));
        const std::string_view line = Net::Trim({at, stop ? stop : eol});
        at = eol < end ? eol + 1 : end;
        if (line.empty())
            continue;
        if (line.front() == '[')
        {
            const size_t close = line.find(']');
            if (close == std::string_view::npos)
                continue;
            const std::string_view head = line.substr(1, close - 1);
            const size_t colon = head.find(':');
            Block b;
            b.kind = head.substr(0, colon);
            if (colon != std::string_view::npos)
                b.name = head.substr(colon + 1);
            // a name tells the blocks apart, and a model or a camera is found by it, in any case
            if (b.kind.size() > 16)
                b.kind.resize(16);
            if (b.name.size() > 64)
                b.name.resize(64);
            out.push_back(std::move(b));
            if (out.size() > max_things)
                return;
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string_view::npos || out.empty() || out.back().lines.size() >= max_lines)
            continue;
        out.back().lines.emplace_back(Net::Trim(line.substr(0, eq)), Net::Trim(line.substr(eq + 1)));
    }
}

// Up to `count` finite numbers separated by commas; false when one is missing or is no number.
bool numbers(pcstr text, float* out, int count)
{
    if (!text)
        return false;
    for (int i = 0; i < count; ++i)
    {
        char* next = nullptr;
        const float v = std::strtof(text, &next);
        if (next == text || !std::isfinite(v))
            return false;
        out[i] = v;
        text = next;
        while (*text == ' ' || *text == '\t')
            ++text;
        if (i + 1 < count)
        {
            if (*text != ',')
                return false;
            ++text;
        }
    }
    return true;
}

bool read_vector(const Block& b, pcstr key, Fvector& out)
{
    float v[3];
    if (!numbers(b.value(key), v, 3))
        return false;
    out.set(v[0], v[1], v[2]);
    return true;
}

void read_number(const Block& b, pcstr key, float& out)
{
    float v;
    if (numbers(b.value(key), &v, 1))
        out = v;
}

void read_pair(const Block& b, pcstr key, Ivector2& out)
{
    float v[2];
    if (numbers(b.value(key), v, 2) && v[0] >= 0.f && v[1] >= v[0] && v[1] < 2.0e9f)
        out.set(int(v[0]), int(v[1]));
}

bool truth(const Block& b, pcstr key)
{
    pcstr v = b.value(key);
    return v && (0 == xr_strcmp(v, "true") || 0 == xr_strcmp(v, "on") || 0 == xr_strcmp(v, "1"));
}

// A box: `position` (read by the caller), `rotation` and `size`, each optional.
void read_box(const Block& b, const Fvector& position, LevelBox& out)
{
    out.position = position;
    read_vector(b, "rotation", out.rotation);
    Fvector size;
    if (read_vector(b, "size", size))
        out.size = size;
    keep_within(out.size, g_thing_box->size);
}

// One optional colour of an environment modifier: said, it is used.
void env_colour(const Block& b, pcstr key, Fvector& out, u16 bit, u16& use)
{
    if (read_vector(b, key, out))
        use |= bit;
}

// One block into `out`. `fogs_before` is how many fog volumes `out` held before this file: the
// cap on them is each file's own, like the cap on things.
pcstr read_block(const Block& b, LevelThings& out, size_t fogs_before)
{
    Fvector position;
    if (!read_vector(b, "position", position))
        return "no position";
    if (b.kind == "sound")
    {
        LevelSound s;
        pcstr name = b.value("name");
        if (!PlainThingName(name))
            return "no sound name";
        s.name = name;
        s.position = position;
        read_number(b, "volume", s.volume);
        read_number(b, "frequency", s.frequency);
        read_pair(b, "active", s.active);
        read_pair(b, "play", s.play);
        read_pair(b, "pause", s.pause);
        keep_within(s.volume, g_thing_sound->volume);
        keep_within(s.frequency, g_thing_sound->frequency);
        out.sounds.push_back(std::move(s));
        return nullptr;
    }
    if (b.kind == "particles")
    {
        LevelParticles p;
        pcstr name = b.value("name");
        if (!PlainThingName(name))
            return "no effect name";
        p.name = name;
        p.position = position;
        read_vector(b, "rotation", p.rotation);
        out.particles.push_back(std::move(p));
        return nullptr;
    }
    if (b.kind == "light")
    {
        LevelLight l;
        l.range = g_thing_light->range;
        l.cone = g_thing_light->cone;
        l.fire_size = g_thing_light->fire_size;
        l.position = position;
        pcstr type = b.value("type");
        l.spot = type && 0 == xr_strcmp(type, "spot");
        if (read_vector(b, "direction", l.direction) && l.direction.square_magnitude() > 1e-6f)
            l.direction.normalize();
        else
            l.direction = g_thing_light->direction;
        read_vector(b, "color", l.color);
        read_number(b, "range", l.range);
        read_number(b, "cone", l.cone);
        l.shadows = truth(b, "shadows");
        pcstr flicker = b.value("flicker");
        l.fire = flicker && 0 == xr_strcmp(flicker, "fire");
        read_number(b, "fire_size", l.fire_size);
        keep_within(l.fire_size, g_thing_light->fire_size_limits);
        keep_within(l.range, g_thing_light->range_limits);
        keep_within(l.cone, g_thing_light->cone_limits);
        keep_within(l.color, g_thing_light->colour_limits);
        out.lights.push_back(l);
        return nullptr;
    }
    if (b.kind == "env")
    {
        LevelEnv e;
        e.radius = g_thing_surroundings->radius;
        e.position = position;
        read_number(b, "radius", e.radius);
        read_number(b, "power", e.power);
        keep_within(e.radius, g_thing_surroundings->radius_limits);
        clamp(e.power, 0.f, 1.f);
        float far_plane = 0.f;
        if (numbers(b.value("far_plane"), &far_plane, 1) && far_plane > 0.f)
        {
            e.far_plane = far_plane;
            e.use |= 1;
        }
        env_colour(b, "fog_color", e.fog_color, 2, e.use);
        float density = 0.f;
        if (numbers(b.value("fog_density"), &density, 1) && density >= 0.f)
        {
            e.fog_density = density;
            e.use |= 4;
        }
        env_colour(b, "ambient", e.ambient, 8, e.use);
        env_colour(b, "sky_color", e.sky_color, 16, e.use);
        env_colour(b, "hemi_color", e.hemi_color, 32, e.use);
        if (!e.use)
            return "it changes nothing";
        out.envs.push_back(e);
        return nullptr;
    }
    if (b.kind == "glow")
    {
        LevelGlow g;
        g.radius = g_thing_glow->radius;
        g.position = position;
        pcstr texture = b.value("texture");
        if (!PlainThingName(texture))
            return "no texture name";
        g.texture = texture;
        // a shader said empty is a shader not said
        if (pcstr shader = b.value("shader"); shader && shader[0])
        {
            if (!PlainThingName(shader))
                return "a shader name that is none";
            g.shader = shader;
        }
        read_number(b, "radius", g.radius);
        read_vector(b, "color", g.color);
        g.fixed = truth(b, "fixed");
        keep_within(g.radius, g.fixed ? g_thing_glow->fixed_limits : g_thing_glow->radius_limits);
        keep_within(g.color, g_thing_glow->colour_limits);
        out.glows.push_back(std::move(g));
        return nullptr;
    }
    if (b.kind == "fog")
    {
        if (out.fogs.size() - fogs_before >= g_thing_fog->fogs)
            return "one fog volume too many for a module's level";
        LevelFog f;
        pcstr profile = b.value("profile");
        if (!PlainThingFile(profile))
            return "no profile name";
        f.profile = profile;
        read_box(b, position, f.box);
        // `occluder = position, rotation, size`: nine numbers a line, any number of lines
        for (const auto& line : b.lines)
        {
            if (line.first != "occluder" || f.occluders.size() >= g_thing_fog->occluders)
                continue;
            float v[9];
            if (!numbers(line.second.c_str(), v, 9))
                return "an occluder that is no nine numbers";
            LevelBox o;
            o.position.set(v[0], v[1], v[2]);
            o.rotation.set(v[3], v[4], v[5]);
            o.size.set(v[6], v[7], v[8]);
            keep_within(o.size, g_thing_box->size);
            f.occluders.push_back(o);
        }
        out.fogs.push_back(std::move(f));
        return nullptr;
    }
    if (b.kind == "model")
    {
        LevelModel m;
        pcstr visual = b.value("visual");
        if (!PlainThingFile(visual))
            return "no visual";
        m.name = b.name;
        m.visual = visual;
        if (pcstr motion = b.value("motion"); motion && motion[0])
        {
            if (!PlainThingName(motion))
                return "a motion name that is none";
            m.motion = motion;
        }
        m.position = position;
        read_vector(b, "rotation", m.rotation);
        read_number(b, "scale", m.scale);
        read_number(b, "speed", m.speed);
        keep_within(m.scale, g_thing_model->scale);
        keep_within(m.speed, g_thing_model->speed);
        if (pcstr parent = b.value("parent"); parent && parent[0])
        {
            pcstr bone = b.value("bone");
            if (!PlainThingName(parent) || !PlainThingName(bone))
                return "a parent without a bone";
            m.parent = parent;
            m.bone = bone;
        }
        out.models.push_back(std::move(m));
        return nullptr;
    }
    if (b.kind == "camera")
    {
        LevelCamera c;
        c.fov = g_thing_camera->fov;
        c.name = b.name;
        c.position = position;
        if (!read_vector(b, "direction", c.direction) || c.direction.square_magnitude() < 1e-6f)
            return "no direction";
        c.direction.normalize();
        read_number(b, "fov", c.fov);
        keep_within(c.fov, g_thing_camera->fov_limits);
        read_number(b, "bank", c.bank);
        out.cameras.push_back(std::move(c));
        return nullptr;
    }
    if (b.kind == "trodden")
    {
        LevelTrodden t;
        t.name = b.name;
        t.position = position;
        t.to = position;
        read_vector(b, "to", t.to);
        if (!numbers(b.value("radius"), &t.radius, 1))
            return "no radius";
        keep_within(t.radius, g_thing_trodden->radius);
        // (a path longer than a level's side is no path)
        if (t.to.distance_to(t.position) > g_thing_trodden->longest)
            return "a path out of the level";
        out.trodden.push_back(std::move(t));
        return nullptr;
    }
    if (b.kind == "link")
    {
        LevelLink l;
        l.name = b.name;
        l.position = position;
        if (!read_vector(b, "to", l.to))
            return "no place it leads to";
        if (!LevelLinkKind(b.value("kind"), l.kind))
            return "no kind this game knows";
        l.both = truth(b, "both");
        if (b.value("cost"))
        {
            read_number(b, "cost", l.cost);
            keep_within(l.cost, g_thing_link->cost);
        }
        out.links.push_back(std::move(l));
        return nullptr;
    }
    if (b.kind == "sound_env")
    {
        LevelSoundEnv e;
        pcstr inner = b.value("inner");
        pcstr outer = b.value("outer");
        if (!PlainThingName(inner) || !PlainThingName(outer))
            return "no environment names";
        e.inner = inner;
        e.outer = outer;
        read_box(b, position, e.box);
        out.sound_envs.push_back(std::move(e));
        return nullptr;
    }
    return "an unknown kind";
}

// What was read last: the level, what its files were (every applying module's file by size and
// time) and the things. A level's load asks three times - the sounds, the effects and lights,
// the environment - and reads and reports once.
struct Read
{
    xr_string level;
    xr_string files;
    LevelThings things;
};

std::mutex g_read_guard;
Read g_read;
const Module* g_owner = nullptr;

xr_string things_path(const Module& m, pcstr level)
{
    xr_string path = m.root.c_str();
    path += "levels" DELIMITER;
    path += level;
    path += DELIMITER "overlay.things";
    return path;
}

// One module's file into `out`; what it holds is counted against the file's own cap.
void read_file(const Module& m, pcstr level, const xr_string& path, LevelThings& out)
{
    xr_vector<u8> raw;
    const DiskRead read = ReadDiskFile(path.c_str(), raw, max_bytes);
    if (read == DiskRead::TooLarge)
        Msg("! [level things] %s: larger than %u MB, refused", path.c_str(), u32(max_bytes >> 20));
    if (read != DiskRead::Done || raw.empty())
        return;
    xr_vector<Block> blocks;
    parse_blocks(raw, blocks);
    if (blocks.size() > max_things)
    {
        Msg("! [level things] %s: more than %u things, the rest of the file is left out", path.c_str(),
            u32(max_things));
        blocks.resize(max_things);
    }
    // the file's own block: its version, never a thing
    int version = 1;
    for (const Block& b : blocks)
        if (b.kind == "things" && b.name.empty())
            if (pcstr v = b.value("version"))
                version = atoi(v);
    if (version > things_version)
    {
        Msg("! [level things] %s: made for a newer game (version %d, this game reads up to %d), refused", path.c_str(),
            version, things_version);
        return;
    }
    if (version < 1)
    {
        Msg("! [level things] %s: [things] says no version, refused", path.c_str());
        return;
    }
    size_t taken = 0;
    const size_t fogs_before = out.fogs.size();
    for (const Block& b : blocks)
    {
        if (b.kind == "things" && b.name.empty())
            continue;
        if (pcstr why = read_block(b, out, fogs_before))
            Msg("! [level things] %s: [%s:%s] %s, left out", path.c_str(), b.kind.c_str(), b.name.c_str(), why);
        else
            ++taken;
    }
    Msg("* [level things] %s: %u things of %s", level, u32(taken), m.id.c_str());
}
} // namespace

bool PlainThingName(pcstr name)
{
    if (!name || !name[0] || xr_strlen(name) >= max_name)
        return false;
    for (pcstr c = name; *c; ++c)
    {
        const bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
            *c == '_' || *c == '-' || *c == '\\' || *c == '/' || *c == '$' || *c == ' ';
        if (!ok)
            return false;
    }
    return true;
}

bool PlainThingFile(pcstr name)
{
    if (!name || !name[0] || xr_strlen(name) >= max_name || strstr(name, ".."))
        return false;
    for (pcstr c = name; *c; ++c)
    {
        const bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
            *c == '_' || *c == '-' || *c == '\\' || *c == '/' || *c == '.';
        if (!ok)
            return false;
    }
    return name[0] != '\\' && name[0] != '/';
}

bool FogProfileReads(const CInifile& profile, xr_string& why)
{
    if (!profile.section_exist("volume") || !profile.line_exist("volume", "EmittersNum"))
    {
        why = "it has no [volume] with EmittersNum";
        return false;
    }
    const u32 count = profile.r_u32("volume", "EmittersNum");
    if (count > g_thing_fog->emitters)
    {
        why = "it names more emitters than a volume takes";
        return false;
    }
    static constexpr pcstr always[] = {
        "Type", "Radius", "Sigma", "FlowDirection", "FlowSpeed", "Density", "ApplyDensity", "ApplyImpulse"};
    static constexpr pcstr draught[] = {"DraughtPeriod", "DraughtPhase", "DraughtAmp"};
    for (u32 i = 0; i < count; ++i)
    {
        string32 section;
        xr_sprintf(section, "emitter%02u", i);
        const auto lacks = [&](pcstr key) {
            if (profile.line_exist(section, key))
                return false;
            why = xr_string("[") + section + "] has no " + key;
            return true;
        };
        if (!profile.section_exist(section))
        {
            why = xr_string("it has no [") + section + "]";
            return false;
        }
        if (std::ranges::any_of(always, lacks) || (!profile.line_exist(section, "Position") && lacks("WorldPosition")))
            return false;
        if (0 == xr_stricmp(profile.r_string(section, "Type"), "SimpleDraught") && std::ranges::any_of(draught, lacks))
            return false;
    }
    return true;
}

bool LevelLinkKind(pcstr word, ELevelLink& kind)
{
    constexpr pcstr words[] = {"jump", "drop", "ladder", "door", "takeoff", "climb"};
    const auto found = std::ranges::find_if(words, [word](pcstr known) { return word && 0 == xr_strcmp(known, word); });
    if (found == std::end(words))
        return false;
    kind = ELevelLink(found - words);
    return true;
}

void ReadLevelThings(pcstr level, LevelThings& out)
{
    out = {};
    if (!XMS::Active() || !level || !level[0])
        return;
    // which files there are, and whether they are the ones read last
    xr_vector<std::pair<const Module*, xr_string>> files;
    xr_string stamp;
    std::lock_guard<std::mutex> lock(g_read_guard);
    for (const Module& m : Modules())
    {
        if (g_owner ? &m != g_owner : !ModuleApplies(m))
            continue;
        xr_string path = things_path(m, level);
        const auto info = Platform::file_info(DiskName(path.c_str()));
        if (!info)
            continue;
        char word[64];
        std::snprintf(word, sizeof(word), "|%lld:%lld", static_cast<long long>(info->size),
            static_cast<long long>(info->modified));
        stamp += path;
        stamp += word;
        files.emplace_back(&m, std::move(path));
    }
    if (g_read.level != level || g_read.files != stamp)
    {
        g_read.level = level;
        g_read.files = stamp;
        g_read.things = {};
        for (const auto& file : files)
            read_file(*file.first, level, file.second, g_read.things);
    }
    out = g_read.things;
}

void SetLevelThingsOwner(const Module* owner)
{
    std::lock_guard<std::mutex> lock(g_read_guard);
    g_owner = owner;
    g_read = {};
}

void ReadLevelThings(LevelThings& out)
{
    out = {};
    if (!FS.path_exist("$level$"))
        return;
    pcstr folder = FS.get_path("$level$")->m_Add;
    if (!folder)
        return;
    xr_string level = folder;
    while (!level.empty() && (level.back() == '\\' || level.back() == '/'))
        level.pop_back();
    if (!level.empty())
        ReadLevelThings(level.c_str(), out);
}
} // namespace XMS
