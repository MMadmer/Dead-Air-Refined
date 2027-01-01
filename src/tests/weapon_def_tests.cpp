// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

// The definitions of weapons and rounds (xrGame/base/weapon_def.h, ammo_def.h): each number is what its section says, upgrades change
// them in turn, and those of the original game are read.

#include "xrCore/xrCore.h"

#include "xrGame/base/ammo_def.h"
#include "xrGame/base/combat/ZoomRange.h"
#include "xrGame/base/section_defs.h"
#include "xrGame/base/weapon_def.h"
#include "xrGame/item/hands_offset.h"
#include "xrScriptEngine/ScriptExporter.hpp"
#include "xrGame/script/script_ini_file.h"

#include "check.h"

#include <string>

namespace
{
// The settings of one test, those of the game while it lives: a weapon asks them for its scopes.
class WeaponSettings
{
public:
    explicit WeaponSettings(std::string text)
        : m_text(std::move(text)), m_reader(m_text.data(), m_text.size()), m_ini(&m_reader), m_before(pSettings)
    {
        pSettings = &m_ini;
    }
    ~WeaponSettings() { pSettings = m_before; }

    const CInifile& ini() const { return m_ini; }

private:
    std::string m_text;
    IReader m_reader;
    CInifile m_ini;
    const CInifile* m_before;
};

const std::string test_rifle = R"([test_rifle]
hit_power = 0.4, 0.3, 0.2
hit_impulse = 100
fire_distance = 600
bullet_speed = 800
fire_dispersion_base = 0.5
use_aim_bullet = false
rpm = 600
ammo_mag_size = 30
ammo_class = test_ammo_a, test_ammo_b
ammo_elapsed = 30
fire_modes = 1, 3, -1
cam_relax_speed = -7
cam_max_angle = 0
cam_max_angle_horz = 20
cam_step_angle_horz = 1.5
cam_dispersion = 0.6
zoom_cam_dispersion = 0.2
misfire_start_condition = 0.9
misfire_end_condition = 0.1
misfire_start_prob = 0.01
misfire_end_prob = 0.41
misfire_condition_ceiling = 0.8
fire_dispersion_condition_factor = 5
condition_shot_dec = 0.001
zoom_enabled = true
hand_dependence = 1
fire_point = 0, 0.1, 0.5
position = 0, 0, 0
orientation = 0, 0, 0
scope_status = 2
scopes_sect = test_mount_near, test_mount_far
silencer_status = 0
grenade_launcher_status = 0
light_range = 5
silencer_light_range = 2

[test_mount_near]
scope_name = test_scope_near
scope_x = 10
scope_hide_bones = Rail, Sight, cap
scope_show_bones =

[test_mount_far]
scope_name = test_scope_far

[test_scope_far]
scope_zoom_factor = 15
scope_dynamic_zoom = true
scope_texture = test_reticle
holder_fov_modifier = 1.2
)";

bool near_to(const float a, const float b) { return _abs(a - b) < 1e-4f; }
} // namespace

TEST(weapon_def, a_weapon_is_read_as_it_is_written)
{
    const WeaponSettings settings(test_rifle);
    const WeaponDef def(settings.ini(), "test_rifle");

    // The master's number stands first, and serves a difficulty that has none.
    const combat::HitPower power{0.4f, 0.2f, 0.3f, 0.4f};
    CHECK(def.stats.hit_power == power);
    CHECK_NEAR(def.stats.interval, 0.1f, 1e-6f);
    CHECK_NEAR(def.stats.actor_interval, 0.1f, 1e-6f);
    CHECK_NEAR(def.stats.dispersion, deg2rad(0.5f), 1e-6f);
    CHECK(def.stats.magazine == 30);
    CHECK_NEAR(def.stats.burst_wear, 0.001f, 1e-7f);

    CHECK(def.fit.ammo.size() == 2 && def.fit.ammo[1] == "test_ammo_b");
    CHECK(def.fit.fire_modes.size() == 3 && def.fit.fire_modes[1] == 3 && def.fit.fire_modes[2] == -1);
    CHECK(def.fit.grenades.empty());
    CHECK(def.fit.silencer.status == ALife::eAddonDisabled);
    CHECK(def.second_fire_point.similar(def.fire_point));

    // What a key of the silenced shot leaves out is that of the loud one.
    CHECK(near_to(def.muzzle.flash.range, 5.f) && near_to(def.silenced_flash.range, 2.f));

    // No zoom of its own: the iron sight's.
    CHECK_NEAR(def.ironsight_zoom, 50.f, 1e-4f);
    CHECK_NEAR(def.bare_ironsight_zoom, 50.f, 1e-4f);
    CHECK(def.auto_spawn_ammo && def.single_handed && def.tracers && !def.tracer_color && !def.zoom_dof);
}

TEST(weapon_def, a_recoil_has_no_sign_and_no_zero)
{
    const WeaponSettings settings(test_rifle);
    const WeaponDef def(settings.ini(), "test_rifle");

    CHECK_NEAR(def.stats.recoil.RelaxSpeed, deg2rad(7.f), 1e-6f);
    CHECK_NEAR(def.stats.recoil.RelaxSpeed_AI, deg2rad(7.f), 1e-6f);
    CHECK(def.stats.recoil.MaxAngleVert > 0.f);
    CHECK_NEAR(def.stats.recoil.DispersionFrac, 0.7f, 1e-6f);
    CHECK(def.stats.recoil.ReturnMode && !def.stats.recoil.StopReturn);

    // An aimed weapon kicks as one from the hip in all its keys leave out.
    CHECK_NEAR(def.stats.aimed_recoil.Dispersion, deg2rad(0.2f), 1e-6f);
    CHECK_NEAR(def.stats.aimed_recoil.MaxAngleHorz, deg2rad(20.f), 1e-6f);
}

TEST(weapon_def, a_burst_climbs_by_its_growth_alone)
{
    const CameraRecoil recoil{.Dispersion = 0.5f, .DispersionInc = 0.1f};
    CHECK_NEAR(recoil.climb(0, 1.f, 1.f), 0.5f, 1e-6f);
    CHECK_NEAR(recoil.climb(3, 1.f, 1.f), 0.8f, 1e-6f);
    // A fault of the weapon and steady hands change the throw of each shot, a silencer the growth too.
    CHECK_NEAR(recoil.climb(3, 2.f, 1.f), 1.3f, 1e-6f);
    CHECK_NEAR(recoil.climb(3, 0.4f, 0.5f), 0.35f, 1e-6f);
}

TEST(weapon_def, a_scope_is_turned_within_its_range)
{
    const combat::ZoomRange scope(4.f);
    CHECK_NEAR(scope.weaker(4.f), 3.3f, 1e-5f);
    CHECK_NEAR(scope.stronger(3.3f), 4.f, 1e-5f);
    float zoom = 4.f;
    for (int step = 0; step < 6; ++step)
        zoom = scope.weaker(zoom);
    CHECK_NEAR(zoom, 1.2f, 1e-5f);
    CHECK(scope.stronger(4.f) == 4.f);

    // What was kept of another range comes back into this one.
    CHECK(scope.held(53.7f) == 4.f && scope.held(3.f) == 3.f);

    // A scope that brings nothing nearer has no steps.
    const combat::ZoomRange plain(1.f);
    CHECK(plain.weaker(1.f) == 1.f && plain.stronger(0.5f) == 0.5f);
}

TEST(weapon_def, the_hands_aim_by_the_place_of_the_scope)
{
    WeaponFit fit;
    fit.scope = ALife::eAddonAttachable;
    const ScopeMount near_mount{}, far_mount{};
    fit.scopes = {&near_mount, &far_mount};
    CHECK(fit.scope_number(0) == 0 && fit.scope_place(0) == &near_mount && !fit.scope_place(2));
    // The one an upgrade builds in is the last, and a weapon made with a scope has one place for it.
    fit.scope = ALife::eAddonPermanent;
    CHECK(fit.scope_number(0) == 1 && fit.scope_place(0) == &far_mount);
    fit.scopes.clear();
    CHECK(fit.scope_number(0) == 0 && !fit.scope_place(0));

    CHECK(hands_offset::of_scope(0) == hands_offset::scope && hands_offset::of_scope(5) == hands_offset::scope + 5);
    CHECK(hands_offset::of_scope(6) == hands_offset::aim);
}

TEST(weapon_def, a_scope_is_found_by_its_place)
{
    const WeaponSettings settings(test_rifle);
    const WeaponDef def(settings.ini(), "test_rifle");

    CHECK(def.fit.scopes.size() == 2);
    const ScopeMount& mount = *def.fit.scopes[0];
    CHECK(mount.name == "test_scope_near" && mount.x == 10 && mount.y == 0);
    CHECK(mount.hidden_bones.size() == 3 && mount.hidden_bones[0] == "rail" && mount.hidden_bones[2] == "cap");
    CHECK(mount.shown_bones.empty());

    const ScopeDef& scope = def_of<ScopeDef>("test_scope_far");
    CHECK_NEAR(scope.zoom, 15.f, 1e-6f);
    CHECK(scope.variable_zoom && !scope.holder_range && scope.holder_fov);
    // The open picture is the scope's own word, never the other one.
    CHECK(scope.texture(false) == "test_reticle" && !scope.texture(true).size());
}

TEST(weapon_def, the_chance_of_a_misfire_follows_its_curve)
{
    const WeaponSettings settings(test_rifle);
    const combat::Misfire misfire = WeaponDef(settings.ini(), "test_rifle").stats.misfire;

    CHECK(!misfire.cubic);
    CHECK_NEAR(misfire.chance(0.81f), 0.f, 1e-6f);
    CHECK_NEAR(misfire.chance(0.8f), 0.01f, 1e-5f);
    CHECK_NEAR(misfire.chance(0.45f), 0.21f, 1e-5f);
    CHECK_NEAR(misfire.chance(0.05f), 0.41f, 1e-5f);

    float last = 0.f;
    for (float condition = 1.f; condition > 0.f; condition -= 0.01f)
    {
        const float chance = misfire.chance(condition);
        CHECK(chance >= last - 1e-6f, "condition %g", condition);
        last = chance;
    }

    const combat::Misfire cubic{.ceiling = 0.75f, .cubic = true, .least_chance = 0.003f, .wear_chance = 0.5f};
    CHECK_NEAR(cubic.chance(0.76f), 0.f, 1e-6f);
    CHECK_NEAR(cubic.chance(0.5f), 0.003f + 0.125f * 0.5f, 1e-5f);
}

TEST(weapon_def, upgrades_change_the_numbers_in_turn)
{
    const WeaponSettings settings(test_rifle + R"(
[test_upgrade_barrel]
fire_dispersion_base = -0.1
hit_power = 0.5
rpm = 200
ammo_mag_size = 15
cam_dispersion = 0.4
PDM_disp_crouch =

[test_upgrade_stock]
rpm = -5000
hit_impulse = 20

[test_upgrade_price]
cost = 100
)");
    const WeaponDef def(settings.ini(), "test_rifle");
    const WeaponUpgradeDef barrel(settings.ini(), "test_upgrade_barrel");
    const WeaponUpgradeDef stock(settings.ini(), "test_upgrade_stock");
    CHECK(!barrel.empty() && !stock.empty());
    CHECK(WeaponUpgradeDef(settings.ini(), "test_upgrade_price").empty());

    combat::WeaponStats stats = def.stats;
    barrel.stats().apply(stats);
    CHECK_NEAR(stats.dispersion, deg2rad(0.4f), 1e-6f);
    // The power is given anew, for every difficulty; the rest is added.
    CHECK(near_to(stats.hit_power[0], 0.5f) && near_to(stats.hit_power[combat::master], 0.5f));
    CHECK_NEAR(stats.interval, 60.f / 800.f, 1e-6f);
    CHECK_NEAR(stats.actor_interval, 60.f / 800.f, 1e-6f);
    CHECK(stats.magazine == 45);
    CHECK_NEAR(stats.recoil.Dispersion, deg2rad(1.f), 1e-6f);
    CHECK_NEAR(stats.aimed_recoil.Dispersion, deg2rad(0.2f), 1e-6f);
    CHECK_NEAR(stats.unsteadiness.crouching, 1.f, 1e-6f);

    // A rate below nothing is not taken; the rest of the same upgrade is.
    stock.stats().apply(stats);
    CHECK_NEAR(stats.interval, 60.f / 800.f, 1e-6f);
    CHECK_NEAR(stats.hit_impulse, 120.f, 1e-4f);
}

TEST(weapon_def, upgrades_change_what_a_weapon_is_put_together_of)
{
    const WeaponSettings settings(test_rifle + R"(
[test_upgrade_mounts]
scope_status = 2
scope_name = test_scope_third
holder_range_modifier = 0.25
silencer_status = 2
silencer_name = test_silencer
silencer_x = 7

[test_upgrade_bolt]
fire_modes = 1
ammo_class = test_ammo_c

[test_upgrade_no_silencer]
silencer_status = 0

[test_upgrade_own_scope]
scope_status = 1
scope_zoom_factor = 12
)");
    WeaponFit fit = WeaponDef(settings.ini(), "test_rifle").fit;

    WeaponUpgradeDef(settings.ini(), "test_upgrade_mounts").apply(fit);
    CHECK(fit.scopes.size() == 3 && fit.scopes[2]->name == "test_scope_third");
    CHECK(fit.silencer.status == ALife::eAddonAttachable && fit.silencer.name == "test_silencer" && fit.silencer.x == 7);
    CHECK_NEAR(fit.holder_range_change, 0.25f, 1e-6f);
    CHECK(fit.ammo.size() == 2 && fit.fire_modes.size() == 3);

    WeaponUpgradeDef(settings.ini(), "test_upgrade_bolt").apply(fit);
    CHECK(fit.ammo.size() == 1 && fit.ammo[0] == "test_ammo_c");
    CHECK(fit.fire_modes.size() == 1);
    CHECK(fit.scopes.size() == 3);

    // The name stays: the silencer may still be on the weapon.
    WeaponUpgradeDef(settings.ini(), "test_upgrade_no_silencer").apply(fit);
    CHECK(fit.silencer.status == ALife::eAddonDisabled && fit.silencer.name == "test_silencer");

    // A scope that is built in is the one in use, whatever place was chosen.
    CHECK(fit.scope_place(1) == fit.scopes[1] && !fit.scope_place(3));
    WeaponUpgradeDef(settings.ini(), "test_upgrade_own_scope").apply(fit);
    CHECK(fit.scope == ALife::eAddonPermanent && fit.scopes.size() == 4);
    CHECK(fit.scope_place(0) == fit.scopes[3] && fit.scopes[3]->section == "test_upgrade_own_scope");
}

TEST(weapon_def, a_later_upgrade_has_the_last_word_on_a_bone)
{
    const WeaponSettings settings(test_rifle + R"(
[test_rifle_marked]:test_rifle
magazined = true
hidden_bones = Stock, rail
magazine_bones = mag_a, Mag_B
collimator_bone = Mark
magazined_icon = true
magazine_x = 12
magazine_y = -3

[test_rifle_belt]:test_rifle
magazine_bones = mag_a, mag_b
magazined_icon = true

[test_upgrade_folding_stock]
visible_bones = stock
hidden_bones = Grip

[test_upgrade_grip]
visible_bones = grip
)");
    const WeaponDef def(settings.ini(), "test_rifle_marked");
    CHECK(def.magazine_bones.size() == 2 && def.magazine_bones[1] == "mag_b");
    CHECK(def.collimator_bone == "mark");
    CHECK(def.magazine_icon && def.magazine_icon->x == 12 && def.magazine_icon->y == -3);
    WeaponFit fit = def.fit;
    CHECK(fit.hidden_bones.size() == 2 && fit.hidden_bones[0] == "stock" && fit.shown_bones.empty());

    // Without a magazine that comes out there is none to show.
    const WeaponDef belt(settings.ini(), "test_rifle_belt");
    CHECK(belt.magazine_bones.empty() && !belt.magazine_icon && !belt.collimator_bone.size());

    const WeaponUpgradeDef stock(settings.ini(), "test_upgrade_folding_stock");
    CHECK(!stock.empty());
    stock.apply(fit);
    CHECK(fit.hidden_bones.size() == 2 && fit.hidden_bones[0] == "rail" && fit.hidden_bones[1] == "grip");
    CHECK(fit.shown_bones.size() == 1 && fit.shown_bones[0] == "stock");

    WeaponUpgradeDef(settings.ini(), "test_upgrade_grip").apply(fit);
    CHECK(fit.hidden_bones.size() == 1 && fit.hidden_bones[0] == "rail");
    CHECK(fit.shown_bones.size() == 2 && fit.shown_bones[1] == "grip");
}

TEST(weapon_def, its_springs_slow_a_quick_weapon)
{
    constexpr u32 mainspring_fouled = 1u << 2, mainspring_worn = 1u << 3;
    constexpr u32 return_spring = 1u << 4 | 1u << 5;
    constexpr u32 all = mainspring_fouled | mainspring_worn | return_spring;

    CHECK_NEAR(combat::worn_interval(0.1f, false, ~all, 2.5f), 0.1f, 1e-6f);
    CHECK_NEAR(combat::worn_interval(0.1f, true, mainspring_fouled, 1.f), 0.11f, 1e-6f);
    CHECK_NEAR(combat::worn_interval(0.1f, true, mainspring_worn, 2.f), 0.16f, 1e-6f);
    CHECK_NEAR(combat::worn_interval(0.1f, true, return_spring, 2.f), 0.1f, 1e-6f);
    CHECK_NEAR(combat::worn_interval(0.1f, false, return_spring, 1.f), 0.16f, 1e-6f);

    // No pause grows past that of a slow weapon, which is not slowed.
    CHECK_NEAR(combat::worn_interval(0.2f, false, all, 2.5f), 0.3f, 1e-6f);
    CHECK_NEAR(combat::worn_interval(0.5f, false, all, 2.5f), 0.5f, 1e-6f);
}

TEST(weapon_def, a_knife_strikes_a_point_or_a_ball)
{
    const std::string blows = R"(
hit_type = wound
hit_type_2 = wound
hit_power_2 = 0.9, 0.7
hit_impulse_2 = 80
wm_size = 0.05
)";
    const WeaponSettings settings("[test_knife_plain]" + blows + "[test_knife_wide]" + blows + R"(splash1_direction = 0, 0, 1
spash1_dist = 1.5
splash1_radius = 0.4
splash1_hits_count = 4
splash1_pervictim_hcount = 2
splash2_direction = 0, 0, 1
splash2_dist = 1.8
splash2_radius = 0.2
splash2_hits_count = 1
splash_hit_divide_factor = 0.5
)");

    const KnifeDef plain(settings.ini(), "test_knife_plain");
    CHECK(!plain.wide);
    CHECK_NEAR(plain.heavy.power, 0.9f, 1e-6f);
    CHECK(plain.light.type == ALife::eHitTypeWound && plain.heavy.type == ALife::eHitTypeWound);

    const KnifeDef wide(settings.ini(), "test_knife_wide");
    CHECK(wide.wide);
    // The key may be spelt as the first configurations had it.
    CHECK_NEAR(wide.light.distance, 1.5f, 1e-6f);
    CHECK(wide.light.hits == 4 && wide.light.hits_per_victim == 2 && wide.heavy.hits_per_victim == 0);
    CHECK_NEAR(wide.next_hit_factor, 0.5f, 1e-6f);
}

TEST(weapon_def, a_round_is_as_its_box_says)
{
    const std::string common = R"(
k_dist = 1.1
k_disp = 0.9
k_hit = 1.2
k_impulse = 1
k_ap = 0.3
k_pierce = 0.3
buck_shot = 1
impair = 1
wm_size = 0.05
tracer = true
inv_weight = 0.6
box_size = 30
)";
    const WeaponSettings settings("[bullet_manager]\nair_resistance_k = 0.5\n[test_ammo_box]" + common +
        "4to1_tracer = true\nmisfire_chance = 7\nfake_grenade_name = test_rocket\n[test_ammo_loose]" + common +
        "k_air_resistance = 0.2\nallow_ricochet = false\nexplosive = true\nbox_weight = 0.1\n");

    const AmmoDef& box = def_of<AmmoDef>("test_ammo_box");
    CHECK_NEAR(box.round.param_s.kHit, 1.2f, 1e-6f);
    CHECK_NEAR(box.round.param_s.kAirRes, 0.5f, 1e-6f);
    CHECK_NEAR(box.round_weight, 0.02f, 1e-6f);
    CHECK_NEAR(box.misfire_chance, 0.99f, 1e-6f);
    CHECK(box.box_size == 30 && !box.keep_empty && box.rocket == "test_rocket");

    // The weight of the item is that of a round when the box has a weight of its own.
    const AmmoDef& loose = def_of<AmmoDef>("test_ammo_loose");
    CHECK_NEAR(loose.round_weight, 0.6f, 1e-6f);
    CHECK_NEAR(loose.empty_weight, 0.1f, 1e-6f);
    CHECK_NEAR(loose.round.param_s.kAirRes, 0.2f, 1e-6f);
    CHECK(loose.weighs_by_round && !loose.costs_by_round && loose.keep_empty && !loose.rocket.size());

    // Nothing of the kind loaded before stays in a round.
    CCartridge round;
    round.Load("test_ammo_box", 2);
    CHECK(round.m_LocalAmmoType == 2 && round.m_flags.test(CCartridge::cf4to1Tracer) &&
        round.m_flags.test(CCartridge::cfRicochet) && round.m_flags.test(CCartridge::cfCanBeUnlimited));
    round.Load("test_ammo_loose", 0);
    CHECK(round.m_ammoSect == "test_ammo_loose" && !round.m_flags.test(CCartridge::cf4to1Tracer) &&
        !round.m_flags.test(CCartridge::cfRicochet) && round.m_flags.test(CCartridge::cfExplosive));
    CHECK_NEAR(round.Weight(), 0.6f, 1e-6f);

    CHECK(!def_of<AmmoDef>("test_ammo_that_is_not_there").round.m_ammoSect.size());
}

TEST(weapon_def, a_script_changes_the_price_of_rounds_alone)
{
    AmmoDef box;
    box.box_size = 30;
    CHECK(box.price_of(300, 30, 1.f) == 300 && box.price_of(300, 10, 1.f) == 100 && box.price_of(300, 10, 0.5f) == 50);
    CHECK(AmmoDef{}.price_of(300, 10, 1.f) == 0);

    AmmoDef loose;
    loose.costs_by_round = true;
    loose.empty_cost = 25;
    CHECK(loose.price_of(10, 30, 1.f) == 325 && loose.price_of(10, 30, 0.9f) == 295 && loose.price_of(10, 30, 0.f) == 25);
    CHECK(loose.price_of(u32(-1), 30, 1.f) == u32(-1));
}

TEST(weapon_def, a_table_in_use_reads_its_sections_again)
{
    const ScopeDef* scope;
    {
        const WeaponSettings before("[test_scope_reread]\nscope_zoom_factor = 10\n");
        scope = &def_of<ScopeDef>("test_scope_reread");
        CHECK_NEAR(scope->zoom, 10.f, 1e-6f);
    }
    const WeaponSettings after("[test_scope_reread]\nscope_zoom_factor = 20\n");
    reread_section_defs();
    CHECK(scope == &def_of<ScopeDef>("test_scope_reread"));
    CHECK_NEAR(scope->zoom, 20.f, 1e-6f);
}

TEST(weapon_def, what_a_script_writes_into_the_settings_is_read)
{
    char text[] = "[test_scope_written]\nscope_zoom_factor = 10\n";
    IReader reader(text, sizeof(text) - 1);
    CScriptIniFile settings(&reader);
    settings.set_readonly(false);
    settings.set_override_names(true);
    const CInifile* const before = pSettings;
    pSettings = &settings;

    const ScopeDef& scope = def_of<ScopeDef>("test_scope_written");
    CHECK_NEAR(scope.zoom, 10.f, 1e-6f);
    settings.w_float("test_scope_written", "scope_zoom_factor", 25.f, nullptr);
    CHECK(&scope == &def_of<ScopeDef>("test_scope_written"));
    CHECK_NEAR(scope.zoom, 25.f, 1e-6f);
    settings.remove_line("test_scope_written", "scope_zoom_factor");
    CHECK(def_of<ScopeDef>("test_scope_written").zoom == ScopeDef().zoom);

    // A section a script makes after somebody asked for it.
    CHECK(def_of<ScopeDef>("test_scope_made").zoom == ScopeDef().zoom);
    settings.w_float("test_scope_made", "scope_zoom_factor", 5.f, nullptr);
    CHECK_NEAR(def_of<ScopeDef>("test_scope_made").zoom, 5.f, 1e-6f);
    pSettings = before;
}

// The weapons Dead Air shipped against their keys, and what each upgrade adds to a weapon.
TEST(weapon_def, the_weapons_of_the_original_game_are_read)
{
    if (!tests::mount_game(true))
        return;
    string_path file;
    const CInifile ini(FS.update_path(file, "$game_config$", "system.ltx"));
    const CInifile* const before = pSettings;
    pSettings = &ini;

    u32 weapons = 0, upgrades = 0;
    for (const CInifile::Sect* section : ini.sections())
    {
        const pcstr name = section->Name.c_str();
        if (ini.line_exist(name, "upgrades") && ini.line_exist(name, "ammo_class"))
        {
            ++weapons;
            const WeaponDef& def = def_of<WeaponDef>(name);
            const float rate = ini.r_float(name, "rpm");
            CHECK(def.stats.interval == (rate > 0.f ? 60.f / rate : flt_max), "%s", name);
            CHECK(def.stats.magazine == ini.r_s32(name, "ammo_mag_size"), "%s", name);
            CHECK(def.stats.bullet_speed == ini.r_float(name, "bullet_speed"), "%s", name);
            CHECK(def.stats.hit_impulse == ini.r_float(name, "hit_impulse"), "%s", name);
            CHECK(def.stats.dispersion == deg2rad(ini.r_float(name, "fire_dispersion_base")), "%s", name);
            CHECK(int(def.fit.ammo.size()) == _GetItemCount(ini.r_string(name, "ammo_class")), "%s", name);
            for (const shared_str& ammo : def.fit.ammo)
            {
                const AmmoDef& round = def_of<AmmoDef>(ammo);
                CHECK(!ini.section_exist(ammo) ||
                    (round.box_size == ini.r_s32(ammo.c_str(), "box_size") &&
                        round.round.param_s.buckShot == ini.r_s32(ammo.c_str(), "buck_shot")), "%s", ammo.c_str());
            }
        }

        if (ini.line_exist(name, "scheme_index") && ini.line_exist(name, "section"))
        {
            const pcstr changes = ini.r_string(name, "section");
            if (!ini.section_exist(changes))
                continue;
            ++upgrades;
            combat::WeaponStats stats;
            stats.bullet_speed = 1000.f;
            stats.interval = stats.burst_interval = stats.actor_interval = 0.1f;
            def_of<WeaponUpgradeDef>(changes).stats().apply(stats);
            const auto added = [&](pcstr key) {
                const pcstr text = ini.read_if_exists<pcstr>(changes, key, "");
                return *text ? float(atof(text)) : 0.f;
            };
            CHECK(stats.magazine == int(added("ammo_mag_size")), "%s", changes);
            CHECK_NEAR(stats.hit_impulse, added("hit_impulse"), 1e-4f, "%s", changes);
            CHECK_NEAR(stats.bullet_speed, 1000.f + added("bullet_speed"), 1e-2f, "%s", changes);
            CHECK_NEAR(stats.dispersion, deg2rad(added("fire_dispersion_base")), 1e-6f, "%s", changes);
            CHECK_NEAR(stats.wear, added("condition_shot_dec"), 1e-7f, "%s", changes);
            CHECK_NEAR(60.f / stats.interval, 600.f + added("rpm"), 1e-1f, "%s", changes);
        }
    }
    pSettings = before;
    CHECK(weapons > 0 && upgrades > 0, "%u weapons, %u upgrades", weapons, upgrades);
}
