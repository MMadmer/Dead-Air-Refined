// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the game takes from modules (docs/dead-air/MODDING.md is the contract, and what a module ships is read for ever):
// the small game of src/tests/small_game holds a module that uses every reader, one that changes the same things after it
// and two that must stay out. All the readers made of them is a golden.
#include "xrCore/xrCore.h"
#include "xrCore/XML/XMLDocument.hpp"
#include "xrXms/xms_assets.h"
#include "xrXms/xms_core.h"
#include "xrXms/xms_level_edits.h"
#include "xrXms/xms_level_things.h"
#include "xrXms/xms_ltx.h"

#include "check.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

extern CInifile* pGameIni;

namespace
{
namespace fs = std::filesystem;

// Lines "<name> <value>", with what is empty or left as it was not said.
struct Report
{
    std::string text;

    void head(const std::string& title) { text += "\n== " + title + "\n"; }
    void line(const std::string& value) { text += value + "\n"; }
    void say(const char* name, const xr_string& value)
    {
        if (!value.empty())
            line(std::format("  {} {}", name, plain(value.c_str())));
    }
    void say(const char* name, const xr_vector<xr_string>& values) { say(name, joined(values)); }
    template <typename Number>
    requires std::is_arithmetic_v<Number>
    void say(const char* name, Number value, Number usual = Number())
    {
        if (value != usual)
            line(std::format("  {} {}", name, value));
    }

    // The text of a game's file, whatever its code page, as a line of the golden.
    static std::string plain(const char* value)
    {
        std::string out;
        for (; *value; ++value)
        {
            if (*value == '\n')
                out += "\\n";
            else if (const unsigned char c = *value; c < 0x20 || c >= 0x7f)
                out += std::format("\\x{:02x}", c);
            else
                out += *value;
        }
        return out;
    }
    static xr_string joined(const xr_vector<xr_string>& values)
    {
        xr_string out;
        for (const xr_string& value : values)
            out += (out.empty() ? "" : ", ") + value;
        return out;
    }
};

std::string triple(const Fvector& v) { return std::format("{:g} {:g} {:g}", v.x, v.y, v.z); }

std::string inside_scratch(const xr_string& path)
{
    const std::string& root = tests::scratch_folder();
    return xr_strnicmp(path.c_str(), root.c_str(), root.size()) ? path.c_str() : path.c_str() + root.size() + 1;
}

// The binary overlays of a level (XMS_ARCHITECTURE.md 8.4).
void write_level_edits(const fs::path& folder)
{
    const auto put = [](std::ofstream& file, auto... values) { (file.write(reinterpret_cast<const char*>(&values), sizeof(values)), ...); };
    std::ofstream cut(folder / "overlay.cut", std::ios::binary);
    cut << "XCU1";
    put(cut, 1u, 2u);
    put(cut, 0u, 1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 0.5f);
    put(cut, 1u, 10.f, 0.f, 10.f, 2.f, 1.f, 2.f, 0.f, 0.25f, 3u, 2u, 0.f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f);
    std::ofstream ai(folder / "overlay.aiedit", std::ios::binary);
    ai << "XAE1";
    put(ai, 1u, 2u);
    put(ai, 1.f, 2.f, 0.f, 0.5f, 0.f, 1.f, 0.f, 0u);
    put(ai, 3.f, 4.f, 0.f, 1.5f, 0.6f, 0.8f, 0.f, 1u);
}

struct SmallGame
{
    CInifile settings;
    XMLDocument window;

    explicit SmallGame(const std::string& config) : settings(config.c_str())
    {
        pSettings = pSettingsGrizzly = pGameIni = &settings;
        // What the engine brings lies under the modules, as in the game.
        settings.xms_load_overlay(GRIZZLY_TESTS_FOLDER
            "/../../packaging/dead-air-x64/compatibility/gamedata/configs/engine/module_characters.ltx");
        XMS::ApplyConfigStage(&settings);
        window.Load("$game_config$", "ui", "window.xml");
    }
};

// The game's start with modules: the file system mounts them, the system config is read and takes what they say.
const SmallGame& start_small_game()
{
    static const SmallGame game = [] {
        const fs::path root = tests::scratch_path();
        fs::copy(fs::path(tests::golden_folder()).parent_path() / "small_game", root, fs::copy_options::recursive);
        write_level_edits(root / "modules" / "first" / "levels" / "l_small");
        tests::start_file_system();
        return SmallGame(tests::scratch_folder() + "\\gamedata\\configs\\system.ltx");
    }();
    return game;
}

void add_config(Report& r, const CInifile& ini)
{
    std::vector<const CInifile::Sect*> sections;
    for (const auto* section : ini.sections())
        sections.push_back(section);
    std::ranges::sort(sections, [](const auto* a, const auto* b) { return xr_strcmp(a->Name, b->Name) < 0; });
    for (const CInifile::Sect* section : sections)
    {
        // The engine's own data are the suite `tuning`'s.
        if (std::string_view(section->Name.c_str()).starts_with("engine_"))
            continue;
        r.line(std::format("[{}]", section->Name.c_str()));
        std::vector<std::string> lines;
        for (const CInifile::Item& item : section->Data)
            lines.push_back(std::format("  {} = {}", item.first.c_str(), Report::plain(item.second ? item.second.c_str() : "<none>")));
        std::ranges::sort(lines);
        for (const std::string& line : lines)
            r.line(line);
    }
}

void add_node(Report& r, CONST_XML_NODE node, int depth)
{
    std::string line(size_t(depth) * 2, ' ');
    line += node->Value();
    for (const char* name : {"name", "x", "y", "width", "height"})
    {
        if (const char* value = node->Attribute(name))
            line += std::format(" {}={}", name, Report::plain(value));
    }
    if (const XmlNode* text = node->FirstChild(); text && text->GetKind() == XmlNode::Kind::Text)
        line += " : " + Report::plain(text->Value());
    r.line(line);
    for (const XmlNode* child = node->FirstElement(); child; child = child->NextElement())
        add_node(r, child, depth + 1);
}

void add_screens(Report& r, const XMS::ScreensRules& s)
{
    for (int i = 0; i < XMS::ScreenSurfaceCount; ++i)
    {
        if (s.only_screens[i] || s.only_music[i] || s.next_track[i])
            r.line(std::format("  surface {}: only screens {}, only music {}, next track {}", i, s.only_screens[i], s.only_music[i], s.next_track[i]));
    }
    r.say("only radio", s.only_radio);
    for (const XMS::ScreenDecl& d : s.screens)
    {
        std::string dates;
        for (const auto& [from, to] : d.dates)
            dates += std::format(" {}..{}", from, to);
        r.line(std::format("  screen {}: show {} weight {:g} music {} hide {} important {} dates{}", d.id.c_str(), d.show, d.weight, int(d.music),
            d.hide, d.important, dates));
        r.say("  levels", d.levels);
        r.say("  modes", d.modes);
        r.say("  tracks", d.tracks);
        r.say("  playlists", d.playlists);
        if (!d.world.empty())
        {
            r.line(std::format("    world {} camera {} time {} runs {} speed {:g} date {} day {} run {}", d.world.c_str(), d.camera.c_str(), d.time,
                d.clock_runs, d.clock_speed, int(d.date), d.date_day, d.days_run));
            r.line(std::format("    weather {} hours {:g} shuffle {} engine {}", Report::joined(d.weathers).c_str(), d.WeatherHours(),
                d.weather_shuffle, d.weather_engine));
        }
        if (d.game_frame)
            r.line(std::format("    the game's frame, blur {:g}", d.game_frame_blur));
        for (const XMS::ScreenLayer& l : d.layers)
            r.line(std::format("    layer {} as {} kind {} fit {} sound {} opacity {:g} at {:g} {:g} {:g} {:g}", l.file.c_str(), l.name.c_str(), int(l.kind),
                int(l.fit), l.sound, l.opacity, l.x, l.y, l.w, l.h));
    }
    for (const XMS::TrackDecl& t : s.tracks)
        r.line(std::format("  track {}: file '{}' sound '{}' as {} play {} radio {} '{}' weight {:g} volume {:g}", t.id.c_str(), t.file.c_str(),
            t.sound.c_str(), t.name.c_str(), t.play, t.radio, t.radio_name.c_str(), t.weight, t.volume));
    for (const XMS::PlaylistDecl& p : s.playlists)
        r.line(std::format("  playlist {}: {} shuffle {} play {} radio {}: {}", p.id.c_str(), Report::plain(p.title.c_str()), p.shuffle, p.play, p.radio,
            Report::joined(p.tracks).c_str()));
}

void add_module(Report& r, const XMS::Module& m)
{
    r.head("module " + std::string(m.id.c_str()));
    if (m.disabled)
        return r.say("disabled", m.disable_reason);
    r.line(std::format("  layer {} ns {} spawns {} root {}", m.layer, m.ns, m.budget_spawns, inside_scratch(m.root)));
    r.say("name", m.name);
    r.say("version", m.version);
    r.say("mode", m.mode);
    r.say("modes", m.modes);
    r.say("author", m.author);
    r.say("description", m.description);
    r.say("website", m.website);
    for (size_t kind = 0; kind < XMS::LinkKinds; ++kind)
        r.say(XMS::LinkKey(XMS::LinkKind(kind)), m.links[kind]);
    r.say("updates", m.update_github);
    r.say("thumbnail", m.thumbnail);
    r.say("tags", m.tags);
    r.say("requires", m.requires_ids);
    r.say("after", m.after_ids);
    r.say("before", m.before_ids);
    r.say("pda", m.pda_layout);
    for (const XMS::ProvidedMode& mode : m.provides_modes)
        r.line(std::format("  brings the mode {}: {}", mode.id.c_str(), Report::plain(mode.title.c_str())));
    for (const XMS::PathMap& map : m.vfs_maps)
        r.line(std::format("  mounts {} from {}", map.from.c_str(), map.to.c_str()));
    for (const XMS::PathMap& map : m.redirect_maps)
        r.line(std::format("  redirects {} to {}", map.from.c_str(), map.to.c_str()));
    for (const XMS::ModuleCommand& c : m.commands)
        r.line(std::format("  command {} = {} help '{}' args '{}' cheat {}", c.name.c_str(), c.function.c_str(), c.help.c_str(), c.args.c_str(), c.cheat));
    if (m.world.declared)
    {
        std::string rules;
        for (u32 i = 0; i < XMS::WorldRules::Count; ++i)
            rules += std::format(" {} {}{}", XMS::WorldRules::Key(i), m.world.keep[i], m.world.player_choice[i] ? " (offered)" : "");
        r.line("  world:" + rules);
        r.say("levels", m.world.levels);
        r.say("area", m.world.area);
        r.say("locked levels", m.world.locked_levels);
        r.say("locked", m.world.locked);
    }
    add_screens(r, m.screens);
    if (const XMS::CursorDecl& c = m.cursor; c.picture.kind != XMS::ScreenLayer::Empty)
        r.line(std::format("  cursor {} as {} over '{}' kind {} size {:g} point {:g} {:g}", c.picture.file.c_str(), c.picture.name.c_str(),
            c.picture.base.c_str(), int(c.picture.kind), c.Size(), c.point_x, c.point_y));
}

std::string stated(bool has, float value) { return has ? std::format("{:g}", value) : "-"; }

std::string box(const XMS::LevelBox& b) { return std::format("at {} turned {} size {}", triple(b.position), triple(b.rotation), triple(b.size)); }
} // namespace

TEST(xms, manifests_and_what_they_mount)
{
    start_small_game();
    Report r;
    for (const XMS::Module& m : XMS::Modules())
        add_module(r, m);

    r.head("files, the last of a name is the one read");
    xr_vector<XMS::OwnedFile> files;
    XMS::FindOwnedFiles("\\", files, 1000);
    for (const XMS::OwnedFile& f : files)
        r.line(std::format("{} of {}: {}", inside_scratch(f.vpath), f.module_id.c_str(), inside_scratch(f.physical)));

    r.head("two owners of one thing");
    for (const XMS::ConflictRow& row : XMS::Conflicts())
        r.line(std::format("{} {}: {} over {}", int(row.kind), inside_scratch(row.subject), inside_scratch(row.winner),
            inside_scratch(row.loser)));

    r.head("who applies in a game");
    for (const char* modes : {"", "qa_first", "survival", "survival,qa_first"})
    {
        XMS::SetActiveModes(modes, {});
        std::string line = std::format("'{}':", modes);
        for (const XMS::Module& m : XMS::Modules())
            line += !m.disabled && XMS::ModuleApplies(m) ? " " + std::string(m.id.c_str()) : "";
        r.line(line);
    }
    // a modifier of the new-game screen is no mode, whoever hands it over
    const xr_vector<xr_string> modifiers{"easy", "hardcore"};
    XMS::SetActiveModes("easy", modifiers);
    CHECK(!XMS::ActiveModesCsv()[0] && !XMS::ModeActive("easy"), "a modifier alone is the plain game");
    XMS::SetActiveModes("Easy,survival, hardcore,qa_first", modifiers);
    CHECK(0 == xr_strcmp(XMS::ActiveModesCsv(), "survival,qa_first"), "the modes stay, in their order");
    XMS::SetActiveModes("", {});
    const XMS::Module* provider = XMS::ModeProvider("qa_first");
    CHECK(provider && provider->id == "qa.first", "the first module that brings a mode offers it");
    tests::golden("xms/modules.txt", r.text);
}

TEST(xms, configs_after_the_modules)
{
    const SmallGame& game = start_small_game();
    Report r;
    r.head("system.ltx");
    add_config(r, game.settings);
    for (const char* name : {"misc\\trade\\trade_military.ltx", "misc\\death_generic.ltx", "misc\\death_items_by_communities.ltx",
             "items\\items\\animations_settings.ltx", "tuning.ltx"})
    {
        r.head(name);
        string_path path;
        add_config(r, CInifile(FS.update_path(path, "$game_config$", name)));
    }
    r.head("ui\\window.xml");
    add_node(r, game.window.GetRoot(), 0);

    // The strings, the characters and their trade are files the game makes for its own loaders.
    std::vector<fs::path> made;
    const fs::path generated = tests::scratch_path() / "appdata" / "xms_generated";
    for (const auto& entry : fs::recursive_directory_iterator(generated))
    {
        if (entry.is_regular_file())
            made.push_back(entry.path());
    }
    std::ranges::sort(made);
    for (const fs::path& path : made)
    {
        r.head("made: " + fs::relative(path, generated).generic_string());
        std::ifstream file(path);
        for (std::string line; std::getline(file, line);)
        {
            // (The game ends a line of a file it makes as Windows does, and only there a stream takes that away.)
            if (line.ends_with('\r'))
                line.pop_back();
            r.line(Report::plain(line.c_str()));
        }
    }
    tests::golden("xms/configs.txt", r.text);
}

TEST(xms, descriptions_of_media)
{
    start_small_game();
    Report r;
    r.head("textures");
    for (const auto& [name, t] : XMS::Assets::Textures())
        r.line(std::format("{}: described {} bump {} '{}' named {} parallax {} detail {} '{}' scale {:g} on colour {} on bump {} material {}", name.c_str(),
            t.described, t.bump, t.bump_name.c_str(), t.bump_named, t.parallax, t.detail, t.detail_name.c_str(), t.detail_scale, t.detail_diffuse,
            t.detail_bump, stated(t.has_material, t.material)));
    r.head("sounds");
    for (const auto& [name, s] : XMS::Assets::Sounds())
        r.line(std::format("{}: from {} to {} volume {} heard {} types '{}' copyrighted {} instead '{}'", name.c_str(), stated(s.has_min, s.min_distance),
            stated(s.has_max, s.max_distance), stated(s.has_volume, s.volume), stated(s.has_ai, s.ai_distance), Report::joined(s.type).c_str(),
            s.copyrighted, s.streamer.c_str()));
    r.head("models");
    if (const XMS::Assets::Model* m = XMS::Assets::FindModel("things\\crate"))
    {
        r.line(std::format("things\\crate: userdata '{}'", Report::plain(m->userdata.c_str())));
        for (const auto& s : m->surfaces)
            r.line(std::format("  surface '{}' '{}'", s.texture.c_str(), s.shader.c_str()));
        for (const auto& b : m->bones)
            r.line(std::format("  bone {} '{}' mass {} material '{}'", b.name.c_str(), b.shape.c_str(), stated(b.has_mass, b.mass), b.material.c_str()));
        for (const auto& a : m->animations)
            r.line(std::format("  motion {} speed {} flags +{:#x} -{:#x}", a.name.c_str(), stated(a.has_speed, a.speed), a.set, a.clear));
    }
    tests::golden("xms/media.txt", r.text);
}

TEST(xms, what_lies_beside_a_level)
{
    start_small_game();
    Report r;
    XMS::LevelThings all;
    XMS::ReadLevelThings("l_small", all);
    for (const XMS::LevelSound& s : all.sounds)
        r.line(std::format("sound {} at {} volume {:g} frequency {:g} active {} {} play {} {} pause {} {}", s.name.c_str(), triple(s.position), s.volume,
            s.frequency, s.active.x, s.active.y, s.play.x, s.play.y, s.pause.x, s.pause.y));
    for (const XMS::LevelParticles& p : all.particles)
        r.line(std::format("particles {} at {} turned {}", p.name.c_str(), triple(p.position), triple(p.rotation)));
    for (const XMS::LevelLight& l : all.lights)
        r.line(std::format("light at {} spot {} to {} color {} range {:g} cone {:g} shadows {} fire {} {:g}", triple(l.position), l.spot, triple(l.direction),
            triple(l.color), l.range, l.cone, l.shadows, l.fire, l.fire_size));
    for (const XMS::LevelEnv& e : all.envs)
        r.line(std::format("env at {} radius {:g} power {:g} far {:g} fog {} {:g} use {}", triple(e.position), e.radius, e.power, e.far_plane,
            triple(e.fog_color), e.fog_density, e.use));
    for (const XMS::LevelGlow& g : all.glows)
        r.line(std::format("glow {} '{}' at {} radius {:g} color {} fixed {}", g.texture.c_str(), g.shader.c_str(), triple(g.position), g.radius,
            triple(g.color), g.fixed));
    for (const XMS::LevelFog& f : all.fogs)
    {
        r.line(std::format("fog {} {}", f.profile.c_str(), box(f.box)));
        for (const XMS::LevelBox& o : f.occluders)
            r.line("  round " + box(o));
    }
    for (const XMS::LevelSoundEnv& e : all.sound_envs)
        r.line(std::format("sound env {} in {} {}", e.inner.c_str(), e.outer.c_str(), box(e.box)));
    for (const XMS::LevelModel& m : all.models)
        r.line(std::format("model {} {} motion '{}' at {} turned {} scale {:g} on '{}' '{}' speed {:g}", m.name.c_str(), m.visual.c_str(), m.motion.c_str(),
            triple(m.position), triple(m.rotation), m.scale, m.parent.c_str(), m.bone.c_str(), m.speed));
    for (const XMS::LevelCamera& c : all.cameras)
        r.line(std::format("camera {} at {} to {} fov {:g} bank {:g}", c.name.c_str(), triple(c.position), triple(c.direction), c.fov, c.bank));
    for (const XMS::LevelTrodden& t : all.trodden)
        r.line(std::format("trodden {} {} to {} radius {:g}", t.name.c_str(), triple(t.position), triple(t.to), t.radius));

    XMS::LevelCuts cuts;
    XMS::ReadLevelCuts("l_small", cuts);
    for (const XMS::CutRegion& c : cuts.regions)
    {
        std::string heights;
        for (const float h : c.heights)
            heights += std::format(" {:g}", h);
        r.line(std::format("cut {} at {} half {} yaw {:g} tolerance {:g} {}x{}{}", c.kind, triple(c.centre), triple(c.half), c.yaw, c.tolerance, c.columns,
            c.rows, heights));
    }
    xr_vector<XMS::AiEdit> edits;
    XMS::ReadAiEdits("l_small", edits);
    for (const XMS::AiEdit& e : edits)
        r.line(std::format("node at {:g} {:g} from {:g} to {:g} normal {} flags {}", e.x, e.z, e.old_y, e.new_y, triple(e.normal), e.flags));
    tests::golden("xms/level.txt", r.text);
}
