// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the configuration says of a weapon, of the addons it takes and of its upgrades, each section read once. A weapon
// keeps the numbers it shoots by and what it is put together of: those of its section, with every upgrade put on it
// applied in turn.
#pragma once

#include "base/combat/WeaponStats.h"
#include "base/alife_space.h"
#include "xrCore/Tuning.h"

#include <cmath>
#include <optional>

// The light of a shot.
struct MuzzleFlash
{
    Fvector color{};
    float range{};
    float color_spread{};
    float range_spread{};
    float time{};
};

struct MuzzleLook
{
    MuzzleFlash flash;
    shared_str flame, smoke;
};

// configs\engine\weapons.ltx: what holds for a weapon whose own section is silent.
struct UsualWeapon
{
    float ironsight_zoom, zoom_time, crosshair_inertion, silencer_spread_most;

    void Read(const Tuning::Section& in)
    {
        in(ironsight_zoom, "ironsight_zoom");
        in(zoom_time, "zoom_time", EPS_S);
        in(crosshair_inertion, "crosshair_inertion");
        in(silencer_spread_most, "silencer_spread_most", 0.f);
    }
};
inline const Tuning::Table<UsualWeapon> g_usual_weapon{"engine_weapon"};

// Whatever shoots, a gun of a helicopter or of a car too.
class GunDef
{
public:
    GunDef() = default;
    GunDef(const CInifile& ini, const shared_str& section);

    shared_str section;
    combat::WeaponStats stats;

    bool flashes{true};
    MuzzleLook muzzle;
    shared_str shot_particles;
    shared_str shell_particles;
    Fvector shell_point{};
};

// A gun that is part of a model.
class MountedGunDef : public GunDef
{
public:
    MountedGunDef() = default;
    MountedGunDef(const CInifile& ini, const shared_str& section);

    shared_str ammo; // the section of the one round it fires
};

// What a scope shows. The section is that of its item, or the weapon's when the weapon is made with it.
class ScopeDef
{
public:
    ScopeDef() = default;
    ScopeDef(const CInifile& ini, const shared_str& section);

    // Its name in scopes.xml; empty: nothing is drawn over the picture.
    const shared_str& texture(bool open) const { return open ? m_open_texture : m_texture; }

    float zoom{};
    bool variable_zoom{};
    shared_str night_vision;
    shared_str detector;
    // How its user sees through it; by the weapon where it does not say.
    std::optional<float> holder_range, holder_fov;

private:
    shared_str m_texture, m_open_texture;
};

// A scope in its place on a weapon.
class ScopeMount
{
public:
    ScopeMount() = default;
    ScopeMount(const CInifile& ini, const shared_str& section);

    shared_str section;
    shared_str name;
    int x{}, y{};
    // Bones of the weapon in the hands: gone with the scope on, and there only with it.
    xr_vector<shared_str> hidden_bones, shown_bones;
};

struct AddonMount
{
    ALife::EWeaponAddonStatus status{ALife::eAddonDisabled};
    shared_str name;
    int x{}, y{};
};

// How a silencer changes the shots.
class SilencerDef
{
public:
    SilencerDef() = default;
    SilencerDef(const CInifile& ini, const shared_str& section);

    float hit_power{1.f};
    float hit_impulse{1.f};
    float bullet_speed{1.f};
    float dispersion{1.f};
    float recoil{1.f};
    float recoil_growth{1.f};
};

class LauncherDef
{
public:
    LauncherDef() = default;
    LauncherDef(const CInifile& ini, const shared_str& section);

    float launch_speed{};
};

// What a weapon is put together of.
struct WeaponFit
{
    xr_vector<shared_str> ammo;
    xr_vector<shared_str> grenades;
    // Rounds of a queue in every mode of fire, -1 for as long as the trigger is held.
    xr_vector<s8> fire_modes;

    ALife::EWeaponAddonStatus scope{ALife::eAddonDisabled};
    xr_vector<const ScopeMount*> scopes;
    // The place in use: the chosen one, or that of the scope an upgrade builds in. Null for none.
    size_t scope_number(size_t chosen) const;
    const ScopeMount* scope_place(size_t chosen) const;
    AddonMount silencer;
    AddonMount launcher;

    // An upgrade's word over that of the scope.
    std::optional<bool> variable_zoom;
    shared_str night_vision, detector;
    float holder_range_change{};
    float holder_fov_change{};

    shared_str silenced_flame, silenced_smoke;

    // Bones of the weapon in the hands: gone whatever hangs on it, and there by the word of an upgrade.
    xr_vector<shared_str> hidden_bones, shown_bones;
};

class WeaponDef : public GunDef
{
public:
    WeaponDef() = default;
    WeaponDef(const CInifile& ini, const shared_str& section);

    WeaponFit fit;
    // Of a weapon made with a scope.
    ScopeDef own_scope;
    // Field of view of the iron sight: with a scope on, and with none.
    float ironsight_zoom{};
    float bare_ironsight_zoom{};
    MuzzleFlash silenced_flash;
    // Of a launcher the weapon is made with.
    float launch_speed{};

    bool auto_spawn_ammo{true};
    bool tri_state_reload{};
    bool detachable_magazine{};
    bool bolt_action{};
    bool always_load{};
    bool uses_condition{true};

    s32 hands{};
    bool single_handed{true};
    Fvector fire_point{};
    Fvector second_fire_point{};
    shared_str second_flame;
    // In the hand and on the back.
    Fmatrix place{Fidentity};
    Fmatrix strapped_place{Fidentity};
    shared_str strap_bones[2];
    bool can_be_strapped{};
    // Of the weapon in the hands, gone with any scope on.
    shared_str scope_hides_bone;
    // Of the weapon in the hands: the mark of its sight, there only for an eye at it.
    shared_str collimator_bone;
    // A detachable magazine for every kind of ammunition, and where the picture of the ammunition lies on the icon,
    // under that of the weapon as an addon; no place: it is not drawn.
    xr_vector<shared_str> magazine_bones;
    std::optional<Ivector2> magazine_icon;

    float zoom_time{};
    bool crosshair_hidden_in_zoom{true};
    std::optional<Fvector> zoom_dof;
    Fvector4 reload_dof{-1.f, -1.f, -1.f, -1.f};
    Fvector4 empty_reload_dof{-1.f, -1.f, -1.f, -1.f};
    float crosshair_inertion{};
    float first_bullet_dispersion{};

    float hud_fov_change{};
    float hud_fov_factor{1.f};
    float zoomed_hud_fov_factor{1.f};
    // A field of view of the hands with the item raised to the eye by `share`, 0 to 1.
    [[nodiscard]] float framed(float fov, float share) const { return fov * std::lerp(hud_fov_factor, zoomed_hud_fov_factor, share); }
    // Degrees: the item is framed the same on every field of view and does not yield to a wall. 0: by the factors.
    float hud_fov{};
    struct NearWall
    {
        float nearest{}, farthest{};
        float hud_fov{};
        float speed{};

        void Read(const Tuning::Section& in);
    } near_wall;

    bool tracers{true};
    std::optional<u8> tracer_color;
    float far_hit_chance{1.f};
    // By the evaluation functions of the simulation.
    u32 main_kind{u32(-1)}, kind{u32(-1)};

    // What wear does, in rounds between two faults.
    struct Faults
    {
        float fouling{}, repeated_fouling{};
        float deformation{};
        float breakage{};
        float quality{1.f};
        u32 possible{};

        void Read(const Tuning::Section& in);
    } faults;
};

// A property an upgrade gives to a weapon.
class WeaponUpgradeDef
{
public:
    WeaponUpgradeDef() = default;
    WeaponUpgradeDef(const CInifile& ini, const shared_str& section);

    // It says nothing of the weapon.
    bool empty() const { return !m_says; }
    const combat::StatChanges& stats() const { return m_stats; }
    void apply(WeaponFit& fit) const;

    // Empty: as they were.
    const xr_vector<shared_str>& ammo() const { return m_fit.ammo; }
    const xr_vector<shared_str>& grenades() const { return m_fit.grenades; }
    const xr_vector<s8>& fire_modes() const { return m_fit.fire_modes; }

private:
    combat::StatChanges m_stats;
    WeaponFit m_fit;
    std::optional<ALife::EWeaponAddonStatus> m_scope, m_silencer, m_launcher;
    bool m_says{};
};

// A blow of a knife.
struct KnifeBlow
{
    ALife::EHitType type{};
    float power{};
    float impulse{};
    // It lands on what is in a ball ahead of the hand: where the ball is, how wide it is, how many bones in it are
    // struck and how many of them one victim may have, 0 for any.
    Fvector direction{};
    float distance{};
    float radius{};
    u32 hits{};
    u32 hits_per_victim{};
};

class KnifeDef
{
public:
    KnifeDef() = default;
    KnifeDef(const CInifile& ini, const shared_str& section);

    // The light one is as strong as the section's shot is.
    KnifeBlow light, heavy;
    // Without the ball a blow lands where the knife points, and nothing of the ball is said.
    bool wide{};
    float next_hit_factor{};
    float mark_size{};
    shared_str material;
};
