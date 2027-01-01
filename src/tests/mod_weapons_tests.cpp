// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What modules may ask of weapons and bullets: how a change of a weapon's numbers is read and how far it goes, whose
// change takes effect first, and how much a script may shoot.
#include "xrCore/xrCore.h"
#include "xrScriptEngine/script_engine.hpp"

#include "xrGame/base/combat/WeaponModifiers.h"
#include "xrGame/level/script_bullets.h"
#include "xrGame/script/mod_weapons_script.h"

#include "check.h"

#include <string>
#include <utility>

namespace
{
combat::WeaponStats rifle()
{
    combat::WeaponStats stats;
    stats.hit_power = combat::HitPower{0.2f, 0.3f, 0.4f, 0.5f};
    stats.hit_impulse = 100.f;
    stats.distance = 600.f;
    stats.dispersion = deg2rad(0.5f);
    stats.interval = 0.1f; // 600 rounds a minute
    stats.burst_interval = 0.1f;
    stats.actor_interval = 0.05f;
    stats.magazine = 30;
    return stats;
}

// One change that has to be taken.
combat::StatModifier change(const pcstr name, const pcstr text)
{
    combat::StatModifier modifier;
    xr_string why;
    CHECK(modifier.add(name, text, why), "%s = %s: %s", name, text, why.c_str());
    return modifier;
}

float changed(const pcstr name, const pcstr text, combat::WeaponStats stats = rifle())
{
    change(name, text).apply(stats);
    return combat::find_stat_key(name)->of(stats);
}

bool refused(const pcstr name, const pcstr text)
{
    combat::StatModifier modifier;
    xr_string why;
    return !modifier.add(name, text, why) && !why.empty() && modifier.empty();
}

// The side of Lua of a part, over native functions that only say what they were asked.
class Part
{
public:
    explicit Part(const ModApi::Part& part, const char* const natives)
    {
        luaL_openlibs(m_state);
        run("xms, said = {}, {} function xms_native_log(line) said[#said + 1] = line end");
        run(natives);
        run(part.lua);
    }
    ~Part() { lua_close(m_state); }
    Part(const Part&) = delete;
    Part& operator=(const Part&) = delete;

    void run(const char* const code, const char* const place = "=test")
    {
        const bool done = !luaL_loadbuffer(m_state, code, xr_strlen(code), place) && !lua_pcall(m_state, 0, 0, 0);
        CHECK(done, "%s", lua_tostring(m_state, -1));
        lua_settop(m_state, 0);
    }

private:
    lua_State* m_state{luaL_newstate()};
};
} // namespace

TEST(mod_weapons, a_plain_number_is_added_and_a_factor_is_a_part)
{
    CHECK_NEAR(changed("hit_impulse", "20"), 120.f, 1e-3f);
    CHECK_NEAR(changed("hit_impulse", "-20"), 80.f, 1e-3f);
    CHECK_NEAR(changed("hit_impulse", " *0.5"), 50.f, 1e-3f);
    CHECK_NEAR(changed("fire_dispersion_base", "0.25"), 0.75f, 1e-4f);
    CHECK_NEAR(changed("ammo_mag_size", "*1.5"), 45.f, 1e-3f);

    combat::WeaponStats stats = rifle();
    change("hit_power", "*2").apply(stats);
    CHECK_NEAR(stats.hit_power[0], 0.4f, 1e-5f);
    CHECK_NEAR(stats.hit_power[combat::master], 1.f, 1e-5f);
    // The power is given anew, as by an upgrade.
    change("hit_power", "0.7, 0.6").apply(stats);
    CHECK_NEAR(stats.hit_power[combat::master], 0.7f, 1e-5f);
    CHECK_NEAR(stats.hit_power[2], 0.6f, 1e-5f);

    CHECK_NEAR(changed("zoom_enabled", "true"), 1.f, 0.f);
    CHECK_NEAR(changed("base_dispersioned_bullets_count", "3"), 3.f, 0.f);
}

TEST(mod_weapons, a_change_ends_at_the_limits)
{
    CHECK_NEAR(changed("hit_impulse", "-1000"), 0.f, 0.f);
    CHECK_NEAR(changed("ammo_mag_size", "-100"), 1.f, 0.f);
    CHECK_NEAR(changed("ammo_mag_size", "5000"), 1000.f, 0.f);
    CHECK_NEAR(changed("rpm", "1000000"), 6000.f, 1.f);
    CHECK_NEAR(changed("rpm", "-1000"), 10.f, 1e-3f);

    // A weapon whose section is past a limit is not brought back by a change of it.
    combat::WeaponStats stats = rifle();
    stats.distance = 9000.f;
    CHECK_NEAR(changed("fire_distance", "100", stats), 9000.f, 0.f);
    CHECK_NEAR(changed("fire_distance", "*0.5", stats), 4500.f, 0.1f);
}

TEST(mod_weapons, the_rate_of_the_player_follows_and_what_does_not_shoot_stays_so)
{
    combat::WeaponStats stats = rifle();
    change("rpm", "*2").apply(stats);
    CHECK_NEAR(stats.interval, 0.05f, 1e-5f);
    CHECK_NEAR(stats.actor_interval, 0.025f, 1e-5f);

    combat::WeaponStats binoculars;
    for (const pcstr name : {"rpm", "rpm_actor", "rpm_mode_2", "ammo_mag_size"})
        change(name, "50").apply(binoculars);
    CHECK(binoculars.interval == flt_max && binoculars.actor_interval == flt_max && binoculars.magazine == 0);
}

TEST(mod_weapons, what_is_wrong_is_refused_by_name)
{
    CHECK(refused("no_such_number", "1"));
    CHECK(refused("hit_power_critical", "1"), "a number without effect");
    CHECK(refused("rpm", "fast"));
    CHECK(refused("rpm", "10x"));
    CHECK(refused("rpm", "inf") && refused("rpm", "nan"));
    CHECK(refused("rpm", "*-1") && refused("rpm", "*1000") && refused("rpm", "*"));
    CHECK(refused("hit_power", "") && refused("hit_power", "0.5, much"));
    CHECK(refused("zoom_enabled", "maybe") && refused("zoom_enabled", "*2"));
    CHECK(refused("scope_zoom_factor", "*2"), "what upgrades add has nothing to multiply");
}

TEST(mod_weapons, the_order_is_that_of_the_keys_and_of_the_owners)
{
    // rpm moves the player's rate along, so that which is first matters.
    xr_string why;
    combat::StatModifier one, other;
    CHECK(one.add("rpm", "*2", why) && one.add("rpm_actor", "100", why));
    CHECK(other.add("rpm_actor", "100", why) && other.add("rpm", "*3", why) && other.add("rpm", "*2", why));
    combat::WeaponStats a = rifle(), b = rifle();
    one.apply(a);
    other.apply(b);
    CHECK_NEAR(a.actor_interval, b.actor_interval, 1e-7f);
    CHECK_NEAR(a.interval, 0.05f, 1e-5f);

    combat::WeaponModifiers modifiers;
    CHECK(modifiers.empty());
    CHECK(modifiers.put("a", change("hit_impulse", "100")));
    CHECK(modifiers.put("b", change("hit_impulse", "*2")));
    combat::WeaponStats stats = rifle();
    modifiers.apply(stats);
    CHECK_NEAR(stats.hit_impulse, 400.f, 1e-2f);

    // Asked again, an owner keeps its place.
    CHECK(modifiers.put("a", change("hit_impulse", "50")));
    stats = rifle();
    modifiers.apply(stats);
    CHECK_NEAR(stats.hit_impulse, 300.f, 1e-2f);

    CHECK(modifiers.drop("a") && !modifiers.drop("a"));
    stats = rifle();
    modifiers.apply(stats);
    CHECK_NEAR(stats.hit_impulse, 200.f, 1e-2f);
}

TEST(mod_weapons, a_weapon_has_so_many_owners_and_no_more)
{
    combat::WeaponModifiers modifiers;
    for (size_t i = 0; i < combat::WeaponModifiers::most_owners; ++i)
        CHECK(modifiers.put(std::to_string(i).c_str(), change("hit_impulse", "1")));
    CHECK(!modifiers.put("late", change("hit_impulse", "1")));
    CHECK(modifiers.put("7", change("hit_impulse", "2")), "who is there already may change its mind");
    combat::WeaponStats stats = rifle();
    modifiers.apply(stats);
    CHECK_NEAR(stats.hit_impulse, 133.f, 1e-2f);
}

TEST(mod_weapons, so_many_bullets_a_second)
{
    Allowance allowance(100.f);
    CHECK(allowance.covers(100.f, 1.f));
    allowance.spend(100.f);
    CHECK(!allowance.covers(1.f, 1.f));
    CHECK(allowance.covers(50.f, 1.5f) && !allowance.covers(51.f, 1.5f));
    CHECK(allowance.covers(100.f, 60.f) && !allowance.covers(101.f, 60.f), "an idle minute is worth a second");
    CHECK(allowance.covers(100.f, 0.f), "a clock that goes back takes nothing away");
}

TEST(mod_weapons, a_shot_stays_within_its_limits)
{
    ScriptShot shot;
    shot.speed = 1e9f;
    shot.power = -1.f;
    shot.distance = 0.f;
    shot.spread = 180.f;
    shot.count = 1000;
    shot.confine();
    CHECK(shot.speed == 2000.f && shot.power == 0.f && shot.distance == 1.f);
    CHECK(shot.spread == g_script_bullets->spread_most && shot.count == g_script_bullets->bullets_most);

    std::string text = R"([test_round]
k_dist = 1
k_disp = 1
k_hit = 1
k_impulse = 1
k_ap = 0.3
k_pierce = 0.3
buck_shot = 1
impair = 1
wm_size = 0.05
tracer = true

[test_bread]
inv_weight = 0.5
)";
    IReader reader(text.data(), text.size());
    const CInifile settings(&reader);
    const CInifile* const before = std::exchange(pSettings, &settings);
    CHECK(!ScriptBullets::flaw("test_round"));
    CHECK(ScriptBullets::flaw("test_bread") && ScriptBullets::flaw("test_nothing") && ScriptBullets::flaw(""));
    pSettings = before;
}

TEST(mod_weapons, the_scripts_side_says_a_mistake_once)
{
    Part part(ModApi::weapons, R"(
        function xms_native_weapon_modify(weapon, owner, changes) asked = { weapon, owner, changes } return true end
        function xms_native_weapon_restore() error("gone offline") end
        function xms_native_weapon_stat() return 5 end
        function xms_native_weapon_stats() return {} end
    )");
    part.run(R"(
        assert(xms.weapons_api == 1)
        local weapon = newproxy()
        assert(xms.weapons.set_modifier(weapon, "my_mod.cold", { rpm = "*0.5" }) == true)
        assert(asked[1] == weapon and asked[2] == "my_mod.cold" and asked[3].rpm == "*0.5")
        assert(xms.weapons.stat(weapon, "rpm") == 5 and xms.weapons.stat(nil, "rpm") == nil)
        for _ = 1, 3 do
            assert(xms.weapons.set_modifier(weapon, "", "section") == false)
            assert(xms.weapons.set_modifier("weapon", "my_mod", {}) == false)
            assert(xms.weapons.clear_modifier(weapon, "my_mod") == false)
        end
        assert(#said == 2, #said)
    )");
}

TEST(mod_weapons, a_bullet_is_asked_for_by_a_module)
{
    Part part(ModApi::bullets, R"(
        function xms_native_bullet_fire(shot, by) if shot.bad then return shot.bad end asked = by return 7 end
    )");
    part.run("assert(xms.bullets_api == 1 and xms.bullets.fire({}) == 7 and asked == 'scripts')");
    part.run("local shot = xms.bullets.fire({}) assert(shot == 7 and asked == 'my_mod')", "@mods/my_mod/guns.script");
    part.run(R"(
        for _ = 1, 3 do
            local shot, why = xms.bullets.fire({ bad = "no owner" })
            assert(shot == nil and why == "no owner")
            assert(xms.bullets.fire("north") == nil)
        end
        assert(#said == 2, #said)
    )");
}
