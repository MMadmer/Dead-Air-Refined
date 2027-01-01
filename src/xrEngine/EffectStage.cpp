// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "EffectStage.h"

#include "IGame_Persistent.h"
#include "Render.h"
#include "da_particle_suppress.h"

#include "xrCore/Text/PathParts.h"
#include "xrCore/xr_ini.h"

#include <algorithm>
#include <utility>

Flags32 ps_effects_flags = {effects_fogs};
int ps_effects_quality = 3;
float ps_effects_budget = 4;

namespace
{
std::optional<std::string> read_effect_file(const std::string_view name)
{
    // Models stand where the others of the game do.
    const bool is_model = name.ends_with(".ogf");
    xr_string file(is_model ? "" : "effects" DELIMITER);
    file.append(name);
    std::ranges::replace(file, '/', _DELIMITER);
    string_path path;
    FS.update_path(path, is_model ? "$game_meshes$" : _game_data_, file.c_str());
    if (!FS.exist(path))
        return {};
    IReader* text_file = FS.r_open(path);
    std::string text(static_cast<const char*>(text_file->pointer()), text_file->length());
    FS.r_close(text_file);
    return text;
}

// particles.xr, then the loose files of gamedata\particles, each in place of the definition of its name or beside them,
// then the rules of the wind and of the simulated fires.
effects::classic::Definitions read_old_definitions()
{
    effects::classic::Definitions all;
    string_path path;
    FS.update_path(path, _game_data_, "particles.xr");
    if (IReader* file = FS.exist(path) ? FS.r_open(path) : nullptr)
    {
        if (!all.load(*file))
            Msg("! [effects] particles.xr is of a version nobody knows");
        FS.r_close(file);
    }

    FS.update_path(path, _game_data_, "particles" DELIMITER);
    FS_FileSet files;
    FS.file_list(files, path, FS_ListFiles, "*.pe,*.pg");
    u32 broken = 0;
    for (const auto& file : files)
    {
        const PathParts parts(file.name);
        std::string name(parts.folder);
        name += parts.name;
        const bool is_group = 0 == xr_stricmp(file.name.c_str() + name.size(), ".pg");
        const CInifile ini((xr_string(path) + file.name).c_str(), TRUE, TRUE, FALSE);
        std::string why;
        if (is_group ? all.load_group(name, ini, why) : all.load_sprite(name, ini, why))
            continue;
        Msg("! [effects] the file %s%s is left out: %s", path, file.name.c_str(), why.c_str());
        ++broken;
    }

    const auto rules = [&](const pcstr name, const auto& resolve) {
        FS.update_path(path, "$game_config$", name);
        if (FS.exist(path))
            resolve(CInifile(path, TRUE));
    };
    rules("dead_air_x64_wind.ltx", [&](const CInifile& ini) { all.resolve_wind(ini); });
    rules("dead_air_x64_fire.ltx", [&](const CInifile& ini) { all.resolve_fluids(ini); });
    all.check_groups();
    std::vector<std::string> silent;
    for (const std::string& name : all.names())
        if (da_particle_suppressed(name.c_str()))
            silent.push_back(name);
    all.leave_out(std::move(silent));
    Msg("* [effects] %zu effects and %zu groups of particles.xr, %zu of them in loose files, %u broken", all.sprites(), all.groups(),
        files.size() - broken, broken);
    return all;
}
} // namespace

EffectStage::EffectStage(const IEnvironment& environment)
    : m_bank(&read_effect_file, read_old_definitions(), [](const std::string& line) { Msg("! [effects] %s", line.c_str()); }),
      m_crowds(environment.EffectsWorld()),
      m_player([this](const std::string_view name) { return m_bank.find(name); }, &m_crowds),
      m_far(m_crowds.ways()),
      m_environment(environment)
{}

float EffectStage::Tick(const float dt)
{
    if (std::exchange(m_quality, ps_effects_quality) != ps_effects_quality)
        m_player.set_quality(u32(ps_effects_quality));
    m_player.set_budget(ps_effects_budget);

    constexpr float step = 1 / 60.f;
    effects::Moment moment;
    moment.dt = std::exchange(m_step, false) ? step : dt * m_pace;
    effects::Viewer& viewer = moment.viewer;
    viewer.position = Device.vCameraPosition;
    viewer.forward = Device.vCameraDirection;
    viewer.up = Device.vCameraTop;
    viewer.right = Device.vCameraRight;
    viewer.farthest = GEnv.Render->ParticlesReach();
    viewer.size_at_one = 0.5f / tanf(deg2rad(Device.fFOV) * 0.5f);
    // The sides of what the camera sees, their fronts to the inside; what is behind the far one is fog.
    const auto at = [](const u32 row, const u32 column) { return (&Device.mFullTransform.i.x)[row * 4 + column]; };
    const auto side = [&](const float sign, const u32 axis) {
        Fplane& plane = viewer.sides[viewer.sides_count++];
        plane.n = {at(0, 3) + sign * at(0, axis), at(1, 3) + sign * at(1, axis), at(2, 3) + sign * at(2, axis)};
        const float length = plane.n.magnitude();
        plane.n.div(length);
        plane.d = (at(3, 3) + sign * at(3, axis)) / length;
    };
    side(1, 0), side(-1, 0), side(1, 1), side(-1, 1);
    // At the lowest quality nothing of an effect shades the world.
    if (ps_effects_quality > 0)
        viewer.shadows.mul(m_environment.SunlightWay(), effects::g_effect_sight->shadow_reach);
    moment.wind = m_environment.BreezeAt(viewer.position);
    const auto [open_wind, gusts] = m_environment.TellOpenWind();
    moment.open_wind = open_wind;
    moment.gusts = gusts;

    m_crowds.begin_tick(moment.dt);
    m_player.tick(moment);
    m_far.go_on(dt, viewer);
    m_crowds.end_tick();
    m_sounds.Take(m_player);
    m_show.make(m_player, viewer);
    return moment.dt;
}

void EffectStage::Reread()
{
    for (const auto& [before, now] : m_bank.reread())
        m_player.replace(before, now);
}
