// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the player sees of himself and of what is before him while no window is open. The game's side
// (xrGame/interface/sources/HudSource.cpp) writes it once a frame; what happens at once - a hit, a message - is told by the
// functions of the model and lies in a list until enough else has happened.
#pragma once

#include "xrInterface/Model/Inventory.h"
#include "xrInterface/Model/ItemDetails.h"

#include <array>

namespace ui
{
enum class HudDegree : u8
{
    None,
    Low,
    Middle,
    High
};

// What is wrong with the player and with what he wears.
enum class HudSign : u8
{
    Bleeding,
    Radiation,
    Hunger,
    Weapon,
    Helmet,
    Outfit,
    Weight,
    Count
};

// What a medicine helps with.
enum class HudBoost : u8
{
    Psi,
    Radiation,
    Chemical,
    Wound,
    Weight,
    Health,
    Power,
    Dose,
    Count
};
struct HudBoostView
{
    int left{}, whole{}; // seconds; 0 left: nothing works

    bool operator==(const HudBoostView&) const = default;
};
// A medicine of a module, by its name; it stands after those of the game.
struct HudNamedBoost
{
    shared_str name;
    shared_str icon; // a pictogram of the interface or a texture
    int left{}, whole{}; // seconds

    bool operator==(const HudNamedBoost&) const = default;
};

// A round sign of the game's HUD that a script shows, by the name of its picture: "ui_inGame2_circle_hunger_red" is the hunger
// at its worst.
struct HudScriptSign
{
    static constexpr u8 Worst = 4;

    shared_str name; // in small letters
    u8 degree{};     // from 1, green, to Worst, red; 0: nothing is wrong

    bool operator==(const HudScriptSign&) const = default;
};
// None: the picture is no such sign.
std::optional<HudScriptSign> script_sign(pcstr picture);

// What an anomaly does to him, by the numbers of the game.
enum class HudHazard : u8
{
    Radiation,
    Fire,
    Acid,
    Psi,
    Count
};
struct HudHazardView
{
    HudDegree level{};  // Low: the protection holds
    bool scripted{};
    bool operator==(const HudHazardView&) const = default;
};

struct HudWeapon
{
    static constexpr int None = -2, Unlimited = -1;

    std::optional<ItemView> icon; // of the cartridges loaded, of the grenade
    int rounds{None}, total{None};
    std::array<int, 3> kinds{None, None, None};
    int kind{};
    int burst{None}; // rounds of one pull of the trigger; None: it does not fire
    int grenades{};
    bool launcher{}, jammed{};

    bool operator==(const HudWeapon&) const = default;
};

// What the key of use does, as its sign.
enum class HudAct : u8
{
    None, // the words of the tip say it
    Take,
    Search,
    Talk,
    Door,
    Locked,
    Skin,
    NoKnife,
    Drive,
    Sleep,
    Fire,
    Switch
};
struct HudTip
{
    u16 object{ItemView::NoObject};
    shared_str text; // ready to show; none: there is nothing to do
    HudAct act{};
    bool refused{}; // it cannot be done
    int drag_key{}; // the key that with the one of use drags away what lies there; 0: it stays where it is

    bool operator==(const HudTip&) const = default;
};

enum class HudRelation : u8
{
    Nobody,
    Friend,
    Neutral,
    Enemy
};
struct HudAim
{
    HudRelation relation{};
    shared_str name;
    int metres{-1}; // to what is looked at; less than 0: it is not told

    bool operator==(const HudAim&) const = default;
};
struct HudCrosshair
{
    bool shown{};
    float spread{};                        // the angle of the cone, in radians
    float length{}, nearest{}, farthest{}; // in shares of the width of the screen

    bool operator==(const HudCrosshair&) const = default;
};

enum class HudNewsKind : u8
{
    Message,
    TaskNew,
    TaskChanged,
    TaskDone,
    TaskFailed,
    TaskCancelled,
    Item,
    Money,
    Stash
};
struct HudNews
{
    u32 number{}; // grows
    HudNewsKind kind{};
    shared_str caption, text, texture, time; // ready to show
    std::optional<ItemView> item;
    int count{};      // of the thing or of the money; less than 0: given away
    float seconds{};  // it stays on the screen
    u32 told{};       // of dwTimeContinual, the last time

    [[nodiscard]] u32 key() const { return number; }
    bool operator==(const HudNews&) const = default;
};

// A hit that took `lost` of the health and came from `from`, a direction of the world.
struct HudHit
{
    u32 number{}; // grows
    Fvector from{};
    float lost{};

    [[nodiscard]] u32 key() const { return number; }
    bool operator==(const HudHit& other) const { return number == other.number; }
};
// A sound of the world, for who does not hear it (AccessibilityOptions::sounds). The dangerous ones stand first.
enum class HudSoundKind : u8
{
    Shot,
    Blast,
    Bullet, // strikes near by
    Beast,
    LastDangerous = Beast,
    Voice,
    Step,
    Thing,
    Count
};
struct HudSound
{
    u32 number{}; // grows
    HudSoundKind kind{};
    Fvector place{};
    float loud{}; // 0 to 1
    u32 told{};   // of dwTimeContinual

    [[nodiscard]] u32 key() const { return number; }
    bool operator==(const HudSound& other) const { return number == other.number; }
};
struct HudGrenade
{
    u16 id{};
    float heading{}; // to it, by the north

    [[nodiscard]] u16 key() const { return id; }
    bool operator==(const HudGrenade&) const = default;
};

enum class HudStepState : u8
{
    Ahead,
    Now,
    Done,
    Failed
};
struct HudStep
{
    shared_str title;
    HudStepState state{};
    bool operator==(const HudStep&) const = default;
};
struct HudTask
{
    bool story{};
    shared_str title, text; // ready to show; no title: there is no such task
    xr_vector<HudStep> steps;

    [[nodiscard]] bool key() const { return story; }
    bool operator==(const HudTask&) const = default;
};

enum class HudGait : u8
{
    Normal,
    Crouch,
    Creep,
    Climb,
    Run,
    Sprint
};

// The small map: whose sheet, how much of it, and the sheet of the storey the player is in.
struct HudMap
{
    shared_str level;
    float zoom{1.f};
    int storey{-1}; // less than 0: the level has one sheet for all of them

    bool operator==(const HudMap&) const = default;
};

struct Hud final : Model
{
    // The player looks with his own eyes and lives; else nothing of the HUD is there.
    Field<bool> alive{*this};
    // The indicators may be told (hud_draw_info).
    Field<bool> told{*this};

    // From 0 to 1, by the hundredth.
    Field<float> health{*this, 1.f}, stamina{*this, 1.f}, radiation{*this}, needle{*this};
    Field<u32> hurts{*this};      // rises with every loss of health at once, however small
    Field<bool> winded{*this};    // he cannot sprint
    Field<bool> bleeds{*this};
    Field<float> armor{*this, -1.f}; // less than 0: he wears none
    Field<float> health_blink{*this}; // a change larger than this is a jump
    Field<std::array<HudDegree, size_t(HudSign::Count)>> signs{*this};
    Field<std::array<HudBoostView, size_t(HudBoost::Count)>> boosts{*this};
    Field<xr_vector<HudNamedBoost>> named_boosts{*this};
    Field<xr_vector<HudScriptSign>> script_signs{*this};
    xr_vector<shared_str> sign_looks; // the names of those the layout can show; the others stay as the script drew them
    Field<std::array<HudHazardView, size_t(HudHazard::Count)>> hazards{*this};
    Field<bool> invincible{*this};

    Field<std::optional<HudWeapon>> weapon{*this};
    List<QuickSlotView> quick{*this};
    List<ItemView> belt{*this};

    Field<HudTip> tip{*this};
    Field<std::optional<ItemView>> pointed{*this}; // what the key of use would take
    Field<float> holding{*this};                   // of the time the key has to be held
    Field<bool> kills{*this};                      // the quick strike of the knife would kill the man before him
    Field<HudAim> aim{*this};
    Field<HudCrosshair> crosshair{*this};

    Field<bool> tasks_shown{*this}; // while the key of the tasks is held
    List<HudTask> tasks{*this};

    Field<HudGait> gait{*this};
    Field<int> noise{*this}; // of 100
    Field<HudMap> place{*this};
    Field<u32> sector{*this, u32(-1)}; // of the level's rooms the player is in
    Field<shared_str> clock{*this};
    Field<u32> contacts{*this}, contact_came{*this}; // how many people are near; rises with every new one

    List<HudNews> news{*this};
    List<HudHit> hits{*this};
    List<HudSound> sounds{*this};
    List<HudGrenade> grenades{*this};

    // Things, and money, of one kind that are still on the screen are counted together.
    void Tell(HudNews&& news);
    void Hit(const Fvector& from, float lost);
    // One that goes on in about the same place is told of a few times a second.
    void Hear(HudSoundKind kind, const Fvector& place, float loud);

    // Those who see the player, and how well: 0 to 1. The one who sees him best counts.
    void SeenBy(u16 who, float how_well);
    void ForgetSeen() { m_seen.clear(); }
    [[nodiscard]] float Seen() const;

    // A save is being written.
    Query<bool> saving;
    // The game, a window or the eyes of a creature keep the crosshair away.
    Query<bool> crosshair_hidden;

private:
    struct Watcher
    {
        u16 who;
        float how_well;
    };
    xr_vector<Watcher> m_seen;
    u32 m_number{};
};
Hud& hud();

// The state of the body as the window of things tells it.
enum class BodyShield : u8
{
    Fire,
    Radiation,
    Acid,
    Psi,
    Wound,
    Bullet,
    Shock,
    Power, // how fast the strength comes back
    Count
};
struct BodyDose
{
    float value{-1.f}; // less than 0: it was not measured yet
    shared_str when;   // ready to show

    bool operator==(const BodyDose&) const = default;
};
struct Body final : Model
{
    Field<bool> known{*this};
    Field<float> satiety{*this}, health{*this}; // by the thousandth
    Field<float> bleeding{*this};
    Field<BodyDose> dose{*this};
    Field<float> armor{*this}, armor_strength{*this}; // the condition of the outfit and what its breast stops
    Field<std::array<float, size_t(BodyShield::Count)>> shields{*this}; // of the most there can be
    Field<float> radiation{*this}, needle{*this};
    Field<xr_vector<ItemFact>> effects{*this}; // of the medicines that work now
};
Body& body();
} // namespace ui
