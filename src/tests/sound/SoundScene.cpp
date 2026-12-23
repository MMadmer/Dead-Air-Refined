// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/xrCore.h"

#include "SoundScene.h"

#include "xrCDB/xrCDB.h"
#include "xrCore/FTimer.h"
#include "xrCore/_fbox.h"
#include "xrSound/Sound.h"

#include <fstream>
#include <numbers>
#include <sstream>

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
        if (section->Name == kind || !strncmp(section->Name.c_str(), kind, strlen(kind)) &&
                section->Name.c_str()[strlen(kind)] == '.')
            names.push_back(section->Name);
    return names;
}

struct Playing
{
    ref_sound sound;
    float from{}, to{ flt_max }, volume{ 1.f }, speed{ 1.f }, seek{ -1.f };
    Fvector position{}, velocity{};
    u32 flags{};
    bool deferred{}, started{}, stopped{};
};

xr_vector<Playing> sounds(const CInifile& ini)
{
    xr_vector<Playing> all;
    for (const shared_str& name : sections(ini, "sound"))
    {
        pcstr s = name.c_str();
        Playing one;
        one.from = number(ini, s, "start", 0.f);
        one.to = number(ini, s, "stop", flt_max);
        one.volume = number(ini, s, "volume", 1.f);
        one.speed = number(ini, s, "speed", 1.f);
        one.seek = number(ini, s, "from", -1.f);
        one.position = vector(ini, s, "position", {});
        one.velocity = vector(ini, s, "velocity", {});
        one.flags = (READ_IF_EXISTS(&ini, r_bool, s, "looped", false) ? sm_Looped : 0) |
            (READ_IF_EXISTS(&ini, r_bool, s, "flat", !ini.line_exist(s, "position")) ? sm_2D : 0);
        one.deferred = READ_IF_EXISTS(&ini, r_bool, s, "fades", false);
        const esound_type type = READ_IF_EXISTS(&ini, r_bool, s, "music", false) ? st_Music : st_Effect;

        const u32 count = u32(number(ini, s, "count", 1.f));
        const float radius = number(ini, s, "radius", 10.f);
        for (u32 i = 0; i < count; ++i)
        {
            Playing& copy = all.emplace_back(one);
            copy.sound.create(ini.r_string(s, "file"), type, sg_SourceType);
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
        one.sound.play_at_pos(nullptr, at, one.flags);
        one.sound.set_volume(one.volume);
        one.sound.set_frequency(one.speed);
        if (one.seek >= 0.f)
            one.sound.set_time(one.seek);
    }
    if (!one.started || !one.sound._feedback())
        return;
    one.sound.set_position(at);
    if (!one.stopped && now >= one.to)
    {
        one.stopped = true;
        one.deferred ? one.sound.stop_deferred() : one.sound.stop();
    }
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
        constexpr u32 sides[6][4] = { { 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 6, 7, 3 }, { 0, 4, 6, 2 },
            { 1, 3, 7, 5 } };
        for (const auto& side : sides)
        {
            faces.add_face_packed_D(corner(side[0]), corner(side[1]), corner(side[2]), 0);
            faces.add_face_packed_D(corner(side[0]), corner(side[2]), corner(side[3]), 0);
        }
    }
    if (!faces.getTS())
        return nullptr;
    auto model = xr_make_unique<CDB::MODEL>();
    model->build(faces.getV(), u32(faces.getVS()), faces.getT(), u32(faces.getTS()));
    return model;
}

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
    if (sscanf_s(value, "%f , %f , %63[^,] , %f , %f", &r.from, &r.to, channel, unsigned(sizeof(channel)), &r.least,
            &r.most) != 5)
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

bool play(const char* scene, Recording& recording, Cost& cost, const std::string& output)
{
    const auto ini = read(scene);
    if (!ini)
        return false;
    ::Random.seed(1);

    SoundOffline to;
    to.rate = u32(number(*ini, "scene", "rate", 48000.f));
    to.speakers = output_channels(
        output.empty() ? std::string(READ_IF_EXISTS(ini, r_string, "scene", "output", "stereo")) : output);
    recording = { to.rate, to.speakers ? to.speakers : 2u };
    cost = {};

    const Flags32 flags = psSoundFlags;
    psSoundFlags.set(ss_EFX, READ_IF_EXISTS(ini, r_bool, "scene", "room", false));

    CSoundManager manager;
    manager.CreateOffline(to);
    const bool ready = manager.IsSoundEnabled();
    if (ready)
    {
        const auto geometry = walls(*ini);
        DefaultSoundScene = GEnv.Sound->create_scene();
        if (geometry)
        {
            Fbox bounds;
            bounds.set(Fvector{ -1000.f, -1000.f, -1000.f }, Fvector{ 1000.f, 1000.f, 1000.f });
            DefaultSoundScene->set_geometry_occ(geometry.get(), bounds);
        }

        const Fvector position = vector(*ini, "listener", "position", {}),
                      velocity = vector(*ini, "listener", "velocity", {});
        Fvector ahead = vector(*ini, "listener", "direction", { 0.f, 0.f, 1.f });
        ahead.normalize();
        const Fvector up{ 0.f, 1.f, 0.f };
        const float turn = number(*ini, "listener", "turn", 0.f);

        const float seconds = number(*ini, "scene", "seconds", 2.f), step = number(*ini, "scene", "step", 1.f / 60.f);
        const Fvector2 hitch =
            ini->line_exist("scene", "hitch") ? ini->r_fvector2("scene", "hitch") : Fvector2{ flt_max, 0.f };
        const size_t frames = size_t(double(seconds) * to.rate);
        recording.samples.resize(frames * recording.channels);
        {
            xr_vector<Playing> playing = sounds(*ini);
            CTimer timer;
            float now = 0.f, dt = step;
            bool stalled = false;
            for (size_t mixed = 0; mixed < frames;)
            {
                for (Playing& one : playing)
                    follow(one, now);
                Fmatrix heading;
                heading.rotateY(deg2rad(turn * now));
                Fvector facing;
                heading.transform_dir(facing, ahead);

                timer.Start();
                manager.StepOffline(Fvector(velocity).mul(now).add(position), facing, up, dt);
                cost.engine_ms += timer.GetElapsed_sec() * 1000.;

                dt = step;
                if (!stalled && now >= hitch.x)
                {
                    stalled = true;
                    dt = hitch.y;
                }
                now += dt;
                const size_t next = std::min(size_t(double(now) * to.rate), frames);
                timer.Start();
                manager.MixOffline(recording.samples.data() + mixed * recording.channels, u32(next - mixed));
                cost.mixer_ms += timer.GetElapsed_sec() * 1000.;
                mixed = next;

                CSound_stats stats;
                GEnv.Sound->statistic(&stats, nullptr);
                cost.voices = std::max(cost.voices, stats._rendered);
            }
        }
        GEnv.Sound->destroy_scene(DefaultSoundScene);
        cost.engine_ms /= seconds;
        cost.mixer_ms /= seconds;
    }
    manager.Destroy();
    psSoundFlags = flags;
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
            near_to(key.c_str(), pair, m.loudness);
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
        else if (kind == "step" && range(value.c_str(), recording.channels, r))
            within(key.c_str(), r, largest_step(recording, r.from, r.to));
        else
            fail(key.c_str(), "'%s' is no expectation", value.c_str());
    }
    return lines;
}
} // namespace sound_check
