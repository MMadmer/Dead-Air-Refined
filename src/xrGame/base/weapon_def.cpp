// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "base/weapon_def.h"
#include "base/ammo_def.h"
#include "base/section_reader.h"
#include "base/section_defs.h"

void WeaponDef::NearWall::Read(const Tuning::Section& in)
{
    in(nearest, "nearest");
    in(farthest, "farthest");
    in(hud_fov, "hud_fov");
    in(speed, "speed");
}

void WeaponDef::Faults::Read(const Tuning::Section& in)
{
    in(fouling, "fouling", EPS_S);
    in(repeated_fouling, "repeated_fouling", EPS_S);
    in(deformation, "deformation", EPS_S);
    in(breakage, "breakage", EPS_S);
}

namespace
{
const Tuning::Table<WeaponDef::NearWall> g_near_wall{"engine_weapon_near_wall"};
const Tuning::Table<WeaponDef::Faults> g_faults{"engine_weapon_faults"};

template <typename T, typename Make>
xr_vector<T> read_list(const pcstr list, Make&& make)
{
    xr_vector<T> items;
    string128 item;
    for (int i = 0, count = _GetItemCount(list); i < count; ++i)
        items.push_back(make(_GetItem(list, i, item)));
    return items;
}

xr_vector<shared_str> read_names(const pcstr list)
{
    return read_list<shared_str>(list, [](pcstr name) { return shared_str(name); });
}

xr_vector<s8> read_fire_modes(const pcstr list)
{
    return read_list<s8>(list, [](pcstr rounds) { return s8(atoi(rounds)); });
}

// The model knows its bones by their lower-case names; blanks part them as well as commas.
xr_vector<shared_str> read_bones(const pcstr list)
{
    string4096 names;
    xr_strcpy(names, list);
    std::replace_if(names, names + xr_strlen(names), [](char c) { return c == ' ' || c == '\t'; }, ',');
    xr_strlwr(names);

    xr_vector<shared_str> bones = read_names(names);
    std::erase_if(bones, [](const shared_str& bone) { return !bone.size(); });
    return bones;
}

// The scopes a weapon takes; the section itself is the place of its only one when it names none.
xr_vector<const ScopeMount*> read_scopes(const SectionReader& read, const shared_str& section)
{
    if (!read.has("scopes_sect"))
        return {&def_of<ScopeMount>(section)};
    return read_list<const ScopeMount*>(
        read.text("scopes_sect"), [](pcstr mount) { return &def_of<ScopeMount>(mount); });
}

AddonMount read_addon(const SectionReader& read, const ALife::EWeaponAddonStatus status, const pcstr prefix)
{
    string64 key;
    AddonMount mount{status};
    read(mount.x, strconcat(sizeof(key), key, prefix, "_x"));
    read(mount.y, strconcat(sizeof(key), key, prefix, "_y"));
    read(mount.name, strconcat(sizeof(key), key, prefix, "_name"));
    if (!mount.name.size())
        Msg("! [%s]: an addon can be on the weapon, and there is no %s", read.section(), key);
    return mount;
}

ALife::EWeaponAddonStatus addon_status(const s32 status) { return ALife::EWeaponAddonStatus(status); }

// The keys `prefix` begins; the ones that are not there stay as they are.
void read_flash(MuzzleFlash& flash, const SectionReader& read, const pcstr prefix)
{
    string64 key;
    read(flash.color, strconcat(sizeof(key), key, prefix, "light_color"));
    read(flash.range, strconcat(sizeof(key), key, prefix, "light_range"));
    read(flash.color_spread, strconcat(sizeof(key), key, prefix, "light_var_color"));
    read(flash.range_spread, strconcat(sizeof(key), key, prefix, "light_var_range"));
    read(flash.time, strconcat(sizeof(key), key, prefix, "light_time"));
}
} // namespace

GunDef::GunDef(const CInifile& ini, const shared_str& section_) : section(section_)
{
    const SectionReader read(ini, section);
    combat::read_gun(stats, ini, read.section());

    bool no_light = false;
    read(no_light, "light_disabled");
    flashes = !no_light;
    if (flashes)
        read_flash(muzzle.flash, read, "");

    read(muzzle.flame, "flame_particles");
    read(muzzle.smoke, "smoke_particles");
    read(shot_particles, "shot_particles");
    read(shell_particles, "shell_particles");
    if (shell_particles.size())
        shell_point = ini.r_fvector3(read.section(), "shell_point");
}

MountedGunDef::MountedGunDef(const CInifile& ini, const shared_str& section_)
    : GunDef(ini, section_), ammo(ini.r_string(section_, "ammo_class"))
{
}

ScopeDef::ScopeDef(const CInifile& ini, const shared_str& section)
{
    const SectionReader read(ini, section);
    read(zoom, "scope_zoom_factor");
    read(variable_zoom, "scope_dynamic_zoom");
    read(night_vision, "scope_nightvision");
    read(detector, "scope_alive_detector");
    read(m_texture, "scope_texture");
    read(m_open_texture, "scope_texture_open");
    read(holder_range, "holder_range_modifier");
    read(holder_fov, "holder_fov_modifier");
}

ScopeMount::ScopeMount(const CInifile& ini, const shared_str& section_) : section(section_)
{
    const SectionReader read(ini, section);
    read(name, "scope_name");
    read(x, "scope_x");
    read(y, "scope_y");
    hidden_bones = read_bones(read.text("scope_hide_bones"));
    shown_bones = read_bones(read.text("scope_show_bones"));
}

SilencerDef::SilencerDef(const CInifile& ini, const shared_str& section)
{
    const SectionReader read(ini, section);
    const auto factor = [&](float& value, pcstr key, float most) {
        read(value, key);
        clamp(value, 0.f, most);
    };
    factor(hit_power, "bullet_hit_power_k", 1.f);
    factor(hit_impulse, "bullet_hit_impulse_k", 1.f);
    factor(bullet_speed, "bullet_speed_k", 1.f);
    factor(dispersion, "fire_dispersion_base_k", g_usual_weapon->silencer_spread_most);
    factor(recoil, "cam_dispersion_k", 1.f);
    factor(recoil_growth, "cam_dispersion_inc_k", 1.f);
}

LauncherDef::LauncherDef(const CInifile& ini, const shared_str& section)
{
    launch_speed = ini.r_float(section, "grenade_vel");
}

WeaponDef::WeaponDef(const CInifile& ini, const shared_str& section_) : GunDef(ini, section_)
{
    const SectionReader read(ini, section);
    const pcstr from = read.section();
    combat::read_weapon(stats, ini, from);

    fit.ammo = read_names(ini.r_string(from, "ammo_class"));
    fit.grenades = read_names(read.text("grenade_class"));
    fit.fire_modes = read_fire_modes(read.text("fire_modes"));
    read(auto_spawn_ammo, "auto_spawn_ammo");
    read(tri_state_reload, "tri_state_reload");
    read(detachable_magazine, "magazined");
    read(bolt_action, "bolt_action");
    read(always_load, "always_load");
    read(uses_condition, "use_condition");

    fit.scope = addon_status(ini.r_s32(from, "scope_status"));
    if (fit.scope == ALife::eAddonAttachable)
        fit.scopes = read_scopes(read, section);
    else if (fit.scope == ALife::eAddonPermanent)
        own_scope = ScopeDef(ini, section);

    const auto addon = [&](pcstr prefix, pcstr status_key) {
        const auto status = addon_status(ini.r_s32(from, status_key));
        return status == ALife::eAddonAttachable ? read_addon(read, status, prefix) : AddonMount{status};
    };
    fit.silencer = addon("silencer", "silencer_status");
    fit.launcher = addon("grenade_launcher", "grenade_launcher_status");
    fit.hidden_bones = read_bones(read.text("hidden_bones"));
    if (fit.launcher.status == ALife::eAddonPermanent)
        launch_speed = ini.read_if_exists<float>(from, "grenade_vel", 0.f);

    read(fit.silenced_flame, "silencer_flame_particles");
    read(fit.silenced_smoke, "silencer_smoke_particles");
    silenced_flash = muzzle.flash;
    read_flash(silenced_flash, read, "silencer_");

    ironsight_zoom = ini.read_if_exists<float>(from, "ironsight_zoom_factor", g_usual_weapon->ironsight_zoom);
    bare_ironsight_zoom = ini.read_if_exists<float>(from, "scope_zoom_factor", ironsight_zoom);

    hands = ini.r_s32(from, "hand_dependence");
    read(single_handed, "single_handed");
    fire_point = second_fire_point = ini.r_fvector3(from, "fire_point");
    read(second_fire_point, "fire_point2");
    read(second_flame, "flame_particles_2");
    read(second_flame, "grenade_flame_particles");

    read(place, "position", "orientation");
    read(strap_bones[0], "strap_bone0");
    read(strap_bones[1], "strap_bone1");
    const bool straps = read.has("strap_position") && read.has("strap_orientation");
    can_be_strapped = straps && read.has("strap_bone0") && read.has("strap_bone1");
    if (straps)
        read(strapped_place, "strap_position", "strap_orientation");
    else
        strapped_place = place;

    const auto bone = [&](pcstr key) {
        string128 name;
        xr_strcpy(name, read.text(key));
        return shared_str(xr_strlwr(name));
    };
    scope_hides_bone = bone("scopes_hide_bone");
    collimator_bone = bone("collimator_bone");
    if (detachable_magazine)
    {
        magazine_bones = read_bones(read.text("magazine_bones"));
        bool drawn = false;
        read(drawn, "magazined_icon");
        if (drawn)
        {
            Ivector2& corner = magazine_icon.emplace().set(0, 0);
            read(corner.x, "magazine_x");
            read(corner.y, "magazine_y");
        }
    }

    // The item's look in the hands is of its section there.
    const pcstr in_hands = read.text("hud");
    zoom_time = g_usual_weapon->zoom_time;
    if (const float seconds = ini.read_if_exists<float>(from, "zoom_rotate_time", zoom_time); _valid(seconds))
        zoom_time = std::max(seconds, EPS_S);
    ini.read_if_exists(crosshair_hidden_in_zoom, in_hands, "zoom_hide_crosshair");
    read(zoom_dof, "zoom_dof");
    if (zoom_dof && Fvector{-1.f, -1.f, -1.f}.similar(*zoom_dof))
        zoom_dof.reset();
    read(reload_dof, "reload_dof");
    read(empty_reload_dof, "reload_empty_dof");
    crosshair_inertion = g_usual_weapon->crosshair_inertion;
    read(crosshair_inertion, "crosshair_inertion");
    bool first_bullet = false;
    read(first_bullet, "use_first_bullet");
    if (first_bullet)
        first_bullet_dispersion = ini.r_float(from, "first_bullet_dispertion");

    read(hud_fov_change, "hud_fov_addition_modifier");
    const pcstr framed_by = ini.line_exist(in_hands, "hud_fov_factor") ? in_hands : from;
    ini.read_if_exists(hud_fov_factor, framed_by, "hud_fov_factor");
    zoomed_hud_fov_factor = ini.read_if_exists<float>(framed_by, "hud_fov_zoom_factor", hud_fov_factor);
    ini.read_if_exists(hud_fov, framed_by, "hud_fov_absolute");
    near_wall = *g_near_wall;
    read(near_wall.nearest, "nearwall_dist_min");
    read(near_wall.farthest, "nearwall_dist_max");
    read(near_wall.hud_fov, "nearwall_target_hud_fov");
    read(near_wall.speed, "nearwall_speed_mod");

    read(tracers, "tracers");
    read(tracer_color, "tracers_color_ID");
    if (tracer_color == u8(-1))
        tracer_color.reset();
    // Every difficulty shoots by the novice's chance.
    read(far_hit_chance, "hit_probability_gd_novice");
    read(main_kind, "ef_main_weapon_type");
    read(kind, "ef_weapon_type");

    // The weapon's own word, then the one for all weapons; one that makes no sense is not heard.
    const auto rounds = [&](float& value, pcstr key) {
        const float common = ini.read_if_exists<float>("inventory", key, value);
        if (const float said = ini.read_if_exists<float>(from, key, common); _valid(said) && said > 0.f)
            value = said;
    };
    faults = *g_faults;
    rounds(faults.fouling, "fault_fouling_rounds");
    rounds(faults.repeated_fouling, "fault_fouling_repeat");
    rounds(faults.deformation, "fault_deform_rounds");
    rounds(faults.breakage, "fault_break_rounds");
    read(faults.quality, "condition_coeff");
    read(faults.possible, "condition_avail");
}

WeaponUpgradeDef::WeaponUpgradeDef(const CInifile& ini, const shared_str& section) : m_stats(ini, section.c_str())
{
    const SectionReader read(ini, section);
    const pcstr from = read.section();
    const auto says = [&](pcstr key) { return *read.text(key) != 0; };

    m_fit.ammo = read_names(read.text("ammo_class"));
    m_fit.grenades = read_names(read.text("grenade_class"));
    m_fit.fire_modes = read_fire_modes(read.text("fire_modes"));

    if (says("scope_status"))
    {
        m_scope = addon_status(ini.r_s32(from, "scope_status"));
        if (m_scope == ALife::eAddonAttachable)
            m_fit.scopes = read_scopes(read, section);
        else if (m_scope == ALife::eAddonPermanent)
            m_fit.scopes = {&def_of<ScopeMount>(section)};
        if (m_scope != ALife::eAddonDisabled)
        {
            if (says("holder_range_modifier"))
                read(m_fit.holder_range_change, "holder_range_modifier");
            if (says("holder_fov_modifier"))
                read(m_fit.holder_fov_change, "holder_fov_modifier");
        }
    }
    if (says("scope_dynamic_zoom"))
        read(m_fit.variable_zoom, "scope_dynamic_zoom");
    read(m_fit.night_vision, "scope_nightvision");
    read(m_fit.detector, "scope_alive_detector");

    const auto addon = [&](std::optional<ALife::EWeaponAddonStatus>& status, AddonMount& mount, pcstr prefix,
                           pcstr status_key) {
        if (!says(status_key))
            return;
        status = addon_status(ini.r_s32(from, status_key));
        if (status != ALife::eAddonDisabled)
            mount = read_addon(read, *status, prefix);
    };
    addon(m_silencer, m_fit.silencer, "silencer", "silencer_status");
    addon(m_launcher, m_fit.launcher, "grenade_launcher", "grenade_launcher_status");
    read(m_fit.silenced_flame, "silencer_flame_particles");
    read(m_fit.silenced_smoke, "silencer_smoke_particles");
    m_fit.hidden_bones = read_bones(read.text("hidden_bones"));
    m_fit.shown_bones = read_bones(read.text("visible_bones"));

    m_says = !m_stats.empty() || !m_fit.ammo.empty() || !m_fit.grenades.empty() || !m_fit.fire_modes.empty() || m_scope ||
        m_fit.variable_zoom || m_fit.night_vision.size() || m_fit.detector.size() || m_silencer || m_launcher ||
        m_fit.silenced_flame.size() || m_fit.silenced_smoke.size() || !m_fit.hidden_bones.empty() ||
        !m_fit.shown_bones.empty();
}

size_t WeaponFit::scope_number(const size_t chosen) const
{
    // The scope an upgrade builds in has the last place, whatever was chosen before.
    return scope == ALife::eAddonPermanent && !scopes.empty() ? scopes.size() - 1 : chosen;
}

const ScopeMount* WeaponFit::scope_place(const size_t chosen) const
{
    const size_t place = scope_number(chosen);
    return place < scopes.size() ? scopes[place] : nullptr;
}

void WeaponUpgradeDef::apply(WeaponFit& fit) const
{
    const auto take = [](auto& value, const auto& said) {
        if (said.size())
            value = said;
    };
    take(fit.ammo, m_fit.ammo);
    take(fit.grenades, m_fit.grenades);
    take(fit.fire_modes, m_fit.fire_modes);

    if (m_scope)
        fit.scope = *m_scope;
    fit.scopes.insert(fit.scopes.end(), m_fit.scopes.begin(), m_fit.scopes.end());
    fit.holder_range_change += m_fit.holder_range_change;
    fit.holder_fov_change += m_fit.holder_fov_change;
    if (m_fit.variable_zoom)
        fit.variable_zoom = m_fit.variable_zoom;
    take(fit.night_vision, m_fit.night_vision);
    take(fit.detector, m_fit.detector);

    // An addon that is taken away keeps its name: it may still be on the weapon.
    const auto mount = [](AddonMount& addon, const std::optional<ALife::EWeaponAddonStatus>& status, const AddonMount& said) {
        if (!status)
            return;
        if (*status != ALife::eAddonDisabled)
            addon = said;
        addon.status = *status;
    };
    mount(fit.silencer, m_silencer, m_fit.silencer);
    mount(fit.launcher, m_launcher, m_fit.launcher);
    take(fit.silenced_flame, m_fit.silenced_flame);
    take(fit.silenced_smoke, m_fit.silenced_smoke);

    // Of two words on one bone the later stands; an upgrade that says both shows it.
    const auto say = [](const xr_vector<shared_str>& bones, xr_vector<shared_str>& list, xr_vector<shared_str>& other) {
        for (const shared_str& bone : bones)
        {
            std::erase(other, bone);
            if (!std::ranges::contains(list, bone))
                list.push_back(bone);
        }
    };
    say(m_fit.hidden_bones, fit.hidden_bones, fit.shown_bones);
    say(m_fit.shown_bones, fit.shown_bones, fit.hidden_bones);
}

KnifeDef::KnifeDef(const CInifile& ini, const shared_str& section)
{
    const SectionReader read(ini, section);
    const pcstr from = read.section();

    light.type = ALife::g_tfString2HitType(ini.r_string(from, "hit_type"));
    heavy.type = ALife::g_tfString2HitType(ini.r_string(from, "hit_type_2"));
    heavy.power = combat::read_hit_power(ini.r_string_wb(from, "hit_power_2").c_str())[combat::master];
    heavy.impulse = ini.r_float(from, "hit_impulse_2");
    mark_size = ini.r_float(from, "wm_size");
    material = g_strike_materials->blade;
    read(material, "material");

    int found = 0;
    string256 missing{};
    const auto part = [&](auto& value, pcstr key, pcstr misspelt = nullptr) {
        const pcstr named = !misspelt || read.has(key) ? key : misspelt;
        if (read.has(named))
        {
            read(value, named);
            ++found;
        }
        else
        {
            xr_strcat(missing, " ");
            xr_strcat(missing, key);
        }
    };
    part(light.direction, "splash1_direction");
    part(light.distance, "splash1_dist", "spash1_dist");
    part(light.radius, "splash1_radius", "spash1_radius");
    part(light.hits, "splash1_hits_count");
    part(light.hits_per_victim, "splash1_pervictim_hcount");
    part(heavy.direction, "splash2_direction");
    part(heavy.distance, "splash2_dist", "spash2_dist");
    part(heavy.radius, "splash2_radius", "spash2_radius");
    part(heavy.hits, "splash2_hits_count");
    part(next_hit_factor, "splash_hit_divide_factor");
    R_ASSERT4(!found || !missing[0], "You need to provide all knife splash parameters or remove them all.",
        "Missing fields are:", missing);
    wide = found != 0;
}
