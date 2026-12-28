// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrCore/Platform/System.h"
#include "xrInterface/Model/xms_screens.h"

int XmsScreens::psSeasonalScreens = 1;

namespace
{
using namespace XMS;

struct Candidate
{
    const Module* module{};
    const ScreenDecl* screen{};
    float weight{1.f};
};

xr_string s_forced[ScreenSurfaceCount];
XmsScreens::Choice s_menu;

// month * 100 + day of today, by the player's clock
u16 today()
{
    const tm local = Platform::local_time(time(nullptr));
    return u16((local.tm_mon + 1) * 100 + local.tm_mday);
}

bool in_season(const ScreenDecl& d)
{
    if (d.dates.empty())
        return true;
    if (!XmsScreens::psSeasonalScreens)
        return false;
    const u16 day = today();
    return std::any_of(d.dates.begin(), d.dates.end(), [&](const std::pair<u16, u16>& r) {
        return r.first <= r.second ? day >= r.first && day <= r.second : day >= r.first || day <= r.second;
    });
}

bool listed(const xr_vector<xr_string>& list, pcstr name)
{
    return std::any_of(list.begin(), list.end(), [&](const xr_string& v) { return 0 == xr_stricmp(v.c_str(), name); });
}

bool has_layer(const ScreenDecl& d)
{
    return std::any_of(d.layers.begin(), d.layers.end(), [](const ScreenLayer& l) { return l.kind != ScreenLayer::Empty; });
}

// A level under the main menu needs a renderer that draws a world without a game (Vulkan) and the level's files.
bool world_drawn(const ScreenDecl& d)
{
    if (d.world.empty())
        return true;
    if (!GEnv.Render)
        return false;
    string_path file;
    return FS.exist(file, "$game_levels$", (d.world + "\\level").c_str());
}

bool shows(const ScreenDecl& d, ScreenSurface surface, pcstr level)
{
    if (!(d.show & (1u << surface)) || d.weight <= 0.f || (!has_layer(d) && d.world.empty() && !d.game_frame) || !in_season(d) ||
        !world_drawn(d))
        return false;
    // the main menu belongs to no game and no level
    if (surface == ScreenMenu)
        return true;
    if (!d.modes.empty() && !std::any_of(d.modes.begin(), d.modes.end(), [](const xr_string& m) { return ModeActive(m.c_str()); }))
        return false;
    return d.levels.empty() || (level && level[0] && listed(d.levels, level));
}

// the last module of the load order that claims the surface has it
template <typename Claims>
const Module* claimant(Claims&& claims)
{
    const auto& modules = Modules();
    for (auto it = modules.rbegin(); it != modules.rend(); ++it)
        if (!it->disabled && claims(*it))
            return &*it;
    return nullptr;
}

template <typename Item>
const Item* weighted(const xr_vector<Item>& items)
{
    float total = 0.f;
    for (const Item& item : items)
        total += item.weight;
    if (items.empty() || total <= 0.f)
        return nullptr;
    float roll = ::Random.randF(total);
    for (const Item& item : items)
    {
        roll -= item.weight;
        if (roll <= 0.f)
            return &item;
    }
    return &items.back();
}

// a track a list holds twice - on its own and in a playlist - plays once a pass
void add_track(XmsScreens::Choice& c, const TrackDecl& t)
{
    if (std::none_of(c.music.tracks.begin(), c.music.tracks.end(), [&](const SoundMusicTrack& x) { return x.name == t.name; }))
        c.music.tracks.push_back({ t.name, t.weight, t.volume });
}

// A playlist's tracks join the list, which plays in order only while every playlist in it says so and no track
// joins it on its own.
void add_playlist(XmsScreens::Choice& c, const ScreensRules& s, const PlaylistDecl& p)
{
    for (const xr_string& id : p.tracks)
        for (const TrackDecl& t : s.tracks)
            if (t.id == id)
                add_track(c, t);
    c.music.in_order = c.music.in_order && !p.shuffle;
}

void music_for(XmsScreens::Choice& c, ScreenSurface surface)
{
    static constexpr pcstr sides[ScreenSurfaceCount] = { "loading", "menu", "pause" };
    const u32 side = surface;
    c.game_music = surface != ScreenLoading;
    c.music.tracks.clear();
    c.music.in_order = true;
    c.music.order_key = xr_string(sides[side]) + ":";
    // what a module plays on the surface: its tracks that say so, shuffled, and its playlists that say so
    const auto surface_music = [&](const Module& m) {
        const size_t before = c.music.tracks.size();
        for (const TrackDecl& t : m.screens.tracks)
            if (t.play & (1u << surface))
            {
                add_track(c, t);
                c.music.in_order = false;
            }
        for (const PlaylistDecl& p : m.screens.playlists)
            if (p.play & (1u << surface))
                add_playlist(c, m.screens, p);
        return c.music.tracks.size() > before;
    };
    const auto done = [&] {
        // the game's own music has no order of a module's
        if (c.game_music || c.music.tracks.empty())
            c.music.in_order = false;
    };

    const Module* only = claimant([&](const Module& m) { return m.screens.only_music[side]; });
    if (only)
    {
        c.game_music = false;
        c.music_claimed = true;
        c.music.next_track = only->screens.next_track[side];
        c.music.order_key += only->id;
        surface_music(*only);
        return done();
    }

    if (c.screen && c.module)
    {
        const ScreenDecl& d = *c.screen;
        switch (d.music)
        {
        case ScreenDecl::MusicNone:
            c.game_music = false;
            c.music_claimed = true;
            return done();
        case ScreenDecl::MusicVideo:
            c.game_music = false;
            c.music_claimed = true;
            c.video_sound = true;
            return done();
        default: break;
        }
        // the screen's own music: the tracks `music` names and the playlists `playlists` names
        if (d.music == ScreenDecl::MusicTracks || !d.playlists.empty())
        {
            c.game_music = false;
            c.music_claimed = true;
            c.music.next_track = c.module->screens.next_track[side];
            c.music.order_key += c.module->id + "." + d.id;
            if (d.music == ScreenDecl::MusicTracks)
                for (const xr_string& id : d.tracks)
                    for (const TrackDecl& t : c.module->screens.tracks)
                        if (t.id == id)
                        {
                            add_track(c, t);
                            c.music.in_order = false;
                        }
            for (const xr_string& id : d.playlists)
                for (const PlaylistDecl& p : c.module->screens.playlists)
                    if (p.id == id)
                        add_playlist(c, c.module->screens, p);
            return done();
        }
    }

    c.music.order_key += "*";
    for (const Module& m : Modules())
        if (!m.disabled && surface_music(m))
            c.music.next_track |= m.screens.next_track[side];
    done();
}

bool forced_choice(XmsScreens::Choice& c, ScreenSurface surface)
{
    const xr_string& forced = s_forced[surface];
    if (forced.empty())
        return false;
    if (forced == "game")
        return true;
    const size_t dot = forced.rfind('.');
    if (dot == xr_string::npos)
        return false;
    const Module* m = FindModule(forced.substr(0, dot).c_str());
    if (!m || m->disabled)
        return false;
    const xr_string id = forced.substr(dot + 1);
    for (const ScreenDecl& d : m->screens.screens)
        if (d.id == id && (has_layer(d) || XmsScreens::DrawsWorld(d) || (d.game_frame && surface == ScreenPause)))
        {
            c.module = m;
            c.screen = &d;
            return true;
        }
    return false;
}
} // namespace

bool XmsScreens::DrawsWorld(const ScreenDecl& screen) { return !screen.world.empty() && world_drawn(screen); }

bool XmsScreens::WaitsForLevel()
{
    if (!s_forced[ScreenLoading].empty())
        return false;
    for (const Module& m : Modules())
    {
        if (m.disabled)
            continue;
        for (const ScreenDecl& d : m.screens.screens)
            if ((d.show & (1u << ScreenLoading)) && has_layer(d) && (!d.levels.empty() || !d.modes.empty()))
                return true;
    }
    return false;
}

XmsScreens::Choice XmsScreens::Choose(ScreenSurface surface, pcstr level, bool named)
{
    Choice c;
    if (!forced_choice(c, surface))
    {
        // Who gives way, from the top: the module that claims the surface with `only`; the screens their modules
        // call important; every other screen of a module, drawn at random; the game's own screen last - with
        // whatever a classic mod made of it.
        xr_vector<Candidate> pool;
        const auto fits = [&](const ScreenDecl& d) { return (!named || !d.levels.empty()) && shows(d, surface, level); };
        const auto add = [&](const Module& m, bool important_only) {
            for (const ScreenDecl& d : m.screens.screens)
                if ((!important_only || d.important) && fits(d))
                    pool.push_back({ &m, &d, d.weight });
        };
        // A claim counts only where the module has something to show: a screen limited to one level
        // leaves every other level to the rest.
        const Module* only = claimant([&](const Module& m) {
            return m.screens.only_screens[surface] && std::any_of(m.screens.screens.begin(), m.screens.screens.end(), fits);
        });
        if (only)
            add(*only, false);
        else
        {
            for (const Module& m : Modules())
                if (!m.disabled)
                    add(m, true);
            if (pool.empty())
                for (const Module& m : Modules())
                    if (!m.disabled)
                        add(m, false);
        }
        if (const Candidate* picked = weighted(pool))
        {
            c.module = picked->module;
            c.screen = picked->screen;
        }
    }
    music_for(c, surface);
    return c;
}

XmsScreens::Choice& XmsScreens::CurrentMenu() { return s_menu; }

XmsScreens::Radio XmsScreens::RadioMusic()
{
    Radio radio;
    radio.only = claimant([](const Module& m) { return m.screens.only_radio; });
    for (const Module& m : Modules())
    {
        if (m.disabled)
            continue;
        for (const TrackDecl& t : m.screens.tracks)
            if (t.radio && !t.radio_name.empty())
            {
                // whether it is copyrighted is its sound's to say, by the name the radio plays it under
                RadioTrack& row = radio.tracks.emplace_back();
                row.module = &m;
                row.track = &t;
                row.sound = t.radio_name;
                row.copyrighted = snd_copyrighted(t.radio_name.c_str());
                row.streamer = snd_replacement(t.radio_name.c_str());
            }
        for (const PlaylistDecl& p : m.screens.playlists)
        {
            if (!p.radio)
                continue;
            RadioPlaylist& row = radio.playlists.emplace_back();
            row.module = &m;
            row.playlist = &p;
            for (const xr_string& id : p.tracks)
                for (const TrackDecl& t : m.screens.tracks)
                    if (t.id == id && !t.radio_name.empty())
                        row.sounds.push_back(t.radio_name);
        }
    }
    return radio;
}

bool XmsScreens::Force(pcstr surface, pcstr what)
{
    ScreenSurface s;
    if (0 == xr_strcmp(surface, "loading"))
        s = ScreenLoading;
    else if (0 == xr_strcmp(surface, "menu"))
        s = ScreenMenu;
    else if (0 == xr_strcmp(surface, "pause"))
        s = ScreenPause;
    else
        return false;
    s_forced[s] = 0 == xr_strcmp(what, "off") ? "" : what;
    return true;
}

void XmsScreens::Describe()
{
    static constexpr pcstr names[ScreenSurfaceCount] = { "loading", "menu", "pause" };
    bool any = false;
    for (const Module& m : Modules())
    {
        if (m.disabled || (m.screens.screens.empty() && m.screens.tracks.empty() && m.screens.playlists.empty()))
            continue;
        any = true;
        const ScreensRules& s = m.screens;
        Msg("* [%s] loading: screens %s, music %s; menu: screens %s, music %s; pause: screens %s, music %s", m.id.c_str(),
            s.only_screens[0] ? "only" : "mix", s.only_music[0] ? "only" : "mix", s.only_screens[1] ? "only" : "mix",
            s.only_music[1] ? "only" : "mix", s.only_screens[2] ? "only" : "mix", s.only_music[2] ? "only" : "mix");
        for (const ScreenDecl& d : s.screens)
        {
            xr_string days;
            for (const auto& [from, to] : d.dates)
                days += xr_string(days.empty() ? "" : ", ") + std::to_string(from / 100).c_str() + "-" + std::to_string(from % 100).c_str() +
                    ".." + std::to_string(to / 100).c_str() + "-" + std::to_string(to % 100).c_str();
            Msg("*   screen %s: %u layer(s), shows on%s%s%s, weight %.2f%s%s%s%s%s%s%s%s", d.id.c_str(), u32(d.layers.size()),
                d.show & (1u << ScreenLoading) ? " loading" : "", d.show & (1u << ScreenMenu) ? " menu" : "",
                d.show & (1u << ScreenPause) ? " pause" : "", d.weight, d.important ? ", important" : "",
                days.empty() ? "" : ", on ", days.c_str(), !days.empty() && !in_season(d) ? " (not now)" : "",
                d.world.empty() ? "" : ", stands on ", d.world.c_str(),
                d.world.empty() ? "" : (world_drawn(d) ? "" : " (not drawn here)"),
                d.game_frame ? ", stands on the game's frame" : "");
        }
        for (const TrackDecl& t : s.tracks)
        {
            Msg("*   track %s: %s, weight %.2f, volume %.2f%s%s", t.id.c_str(), t.name.c_str(), t.weight, t.volume,
                t.radio ? ", on the radio" : "", snd_copyrighted(t.name.c_str()) ? ", copyrighted" : "");
            if (!t.radio_name.empty() && t.radio_name != t.name)
                Msg("*     the radio plays it as %s", t.radio_name.c_str());
        }
        for (const PlaylistDecl& p : s.playlists)
        {
            xr_string ids;
            for (const xr_string& id : p.tracks)
                ids += (ids.empty() ? "" : ", ") + id;
            xr_string plays;
            static constexpr pcstr sides[ScreenSurfaceCount] = { "loading", "menu", "pause" };
            for (u32 i = 0; i < ScreenSurfaceCount; ++i)
                if (p.play & (1u << i))
                    plays += xr_string(" ") + sides[i];
            if (p.radio)
                plays += " radio";
            Msg("*   playlist %s \"%s\": %s, %u track(s): %s; plays on%s", p.id.c_str(), p.title.c_str(),
                p.shuffle ? "shuffle" : "list", u32(p.tracks.size()), ids.c_str(), plays.empty() ? " screens that name it" : plays.c_str());
        }
        if (s.only_radio)
            Msg("*   radio: music only");
    }
    if (!any)
        Msg("* XMS: no module brings screens or music");
    const Radio radio = RadioMusic();
    Msg("* radio now: %u track(s), %u playlist(s)%s%s", u32(radio.tracks.size()), u32(radio.playlists.size()),
        radio.only ? ", music only of " : "", radio.only ? radio.only->id.c_str() : "");
    if (psSoundStreamerMode)
        for (const RadioTrack& t : radio.tracks)
            if (t.copyrighted)
                Msg("*   streamer mode: %s %s", t.sound.c_str(),
                    t.streamer.empty() ? "does not play" : ("plays " + t.streamer + " instead").c_str());
    for (u32 i = 0; i < ScreenSurfaceCount; ++i)
    {
        const Choice c = Choose(ScreenSurface(i), nullptr);
        Msg("* %s now: %s.%s, %u track(s)%s%s", names[i], c.module ? c.module->id.c_str() : "game", c.screen ? c.screen->id.c_str() : "own",
            u32(c.music.tracks.size()), c.game_music ? " + the game's music" : "", c.video_sound ? " + the video's sound" : "");
        if (!s_forced[i].empty())
            Msg("*   forced: %s", s_forced[i].c_str());
    }
}
