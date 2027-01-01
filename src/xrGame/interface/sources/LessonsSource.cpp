// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/Sources.h"

#include "xrInterface/Model/Lessons.h"
#include "xrInterface/Views/Hud/UIWeaponWheel.h"
#include "xrInterface/Views/Talk/UITalkWnd.h"

#include "interface/GameUI.h"
#include "item/Inventory.h"
#include "item/Torch.h"
#include "item/Weapon.h"
#include "item/inventory_item.h"
#include "level/Actor_Flags.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/Interaction.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "object/PhysicsShellHolder.h"
#include "object/frame_systems.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "player/PlayerData.h"
#include "player/QuickSlots.h"
#include "player/hazard_sense.h"
#include "xrCDB/ISpatial.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCore/Tuning.h"
#include "xrEngine/AddedActions.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Render.h"
#include "xrEngine/xr_input.h"
#include "xrEngine/xr_level_controller.h"
#include "xrPhysics/IPHWorld.h"
#include "xrScriptEngine/script_engine.hpp"

class CUISequencer;
extern CUISequencer* g_tutorial;
extern CUISequencer* g_tutorial2;
extern bool g_bDisableAllInput;

namespace
{
struct LessonFacts
{
    float quiet_after_fight, wound_from, landing_lasts, held_long, too_dark, wounded_health, wounded_bleeding;
    void Read(const Tuning::Section& in)
    {
        in(quiet_after_fight, "quiet_after_fight");
        in(wound_from, "wound_from");
        in(landing_lasts, "landing_lasts");
        in(held_long, "held_long");
        in(too_dark, "too_dark");
        in(wounded_health, "wounded_health");
        in(wounded_bleeding, "wounded_bleeding");
    }
};
const Tuning::Table<LessonFacts> g_facts{"engine_lesson_facts"};

struct LessonDrop
{
    float looks_along, chest, over_the_edge;
    Fvector2 landed_within;
    void Read(const Tuning::Section& in)
    {
        in(looks_along, "looks_along", EPS_L);
        in(chest, "chest");
        in(over_the_edge, "over_the_edge");
        in(landed_within, "landed_within");
    }
};
const Tuning::Table<LessonDrop> g_drop{"engine_lesson_drop"};

struct LessonCorner
{
    float looks_along, wall_within, aside, room;
    void Read(const Tuning::Section& in)
    {
        in(looks_along, "looks_along", EPS_L);
        in(wall_within, "wall_within");
        in(aside, "aside");
        in(room, "room");
    }
};
const Tuning::Table<LessonCorner> g_corner{"engine_lesson_corner"};

struct LessonThings
{
    float within;
    u32 many;
    void Read(const Tuning::Section& in)
    {
        in(within, "within");
        in(many, "many");
    }
};
const Tuning::Table<LessonThings> g_things{"engine_lesson_things"};

CActor* learner()
{
    CActor* const actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentEntity()) : nullptr;
    return actor && actor->g_Alive() ? actor : nullptr;
}

bool is_pressed(int action)
{
    bool down = false;
    ForAllActionKeys(EGameActions(action), [&](size_t, int key)
    {
        down = pInput->iGetAsyncKeyState(key);
        return down;
    });
    return down;
}

// The button of the quick slot that holds a thing `suits` says yes to, -1: there is none.
template <typename Suits>
int quick_slot_with(const CActor& actor, Suits&& suits)
{
    for (size_t i = 0; i < QuickSlots::Count(); ++i)
    {
        const shared_str section = g_quick_use_slots[i];
        if (section.size() && actor.inventory().GetQuick(section) && suits(section))
            return QuickUseAction(i);
    }
    return -1;
}

// Something solid within `range` of the eyes.
bool is_wall(const Fvector& from, const Fvector& way, float range)
{
    return Level().ObjectSpace.RayTest(from, way, range, collide::rqtStatic, nullptr, nullptr);
}

// Hands the model its frames, and watches for a fight: whoever loses health is in one, unless a landing took it.
class CLessonsWatch final : public pureFrame
{
public:
    void OnFrame() override
    {
        if (Device.Paused())
            return;
        if (load_screen_renderer.IsActive())
            return Reset();
        if (const CActor* const actor = learner())
            Watch(*actor);
        ui::lessons().Look(Device.fTimeGlobal);
    }
    bool Calm() const { return Since(m_fight) > g_facts->quiet_after_fight; }
    // He has just come down hard on his feet; the shock of it has passed.
    bool HasLandedHard() const
    {
        const Fvector2 within = g_drop->landed_within;
        return Since(m_hard_landing) > within.x && Since(m_hard_landing) < within.y;
    }
    void Reset() { *this = {}; }

private:
    static constexpr float never = -1000.f;
    static float Since(float moment) { return Device.fTimeGlobal - moment; }

    void Watch(const CActor& actor)
    {
        if (!fis_zero(actor.character_physics_support()->movement()->gcontact_HealthLost))
            m_landing = m_hard_landing = Device.fTimeGlobal;
        if (actor.IsFallRolling())
            m_hard_landing = never;
        const float health = actor.GetfHealth();
        if (health < m_health - g_facts->wound_from && Since(m_landing) > g_facts->landing_lasts)
            m_fight = Device.fTimeGlobal;
        m_health = health;
    }

    float m_health{};
    float m_fight{never};
    float m_landing{never};
    float m_hard_landing{never};
};
CLessonsWatch s_lessons_watch;

// He stands before a drop that hurts and does not kill, or has just come down one on his feet.
ui::LessonFact is_at_drop(CActor& actor)
{
    if (s_lessons_watch.HasLandedHard())
        return {true};
    const CPHMovementControl& body = *actor.character_physics_support()->movement();
    if (actor.sitting() || body.Environment() != peOnGround)
        return {};
    Fvector ahead = Device.vCameraDirection;
    ahead.y = 0.f;
    if (ahead.magnitude() < g_drop->looks_along)
        return {};
    ahead.normalize();
    const Fvector chest = actor.Position() + Fvector{0.f, g_drop->chest, 0.f};
    const float over_the_edge = g_drop->over_the_edge;
    constexpr auto solid = collide::rq_target(collide::rqtStatic | collide::rqtObject | collide::rqtObstacle);
    if (Level().ObjectSpace.RayTest(chest, ahead, over_the_edge, solid, nullptr, &actor))
        return {};
    const auto fall_to = [](float speed) { return speed * speed * 0.5f / physics_world()->Gravity(); };
    const float deepest = fall_to(body.GetMaxCrashSpeed());
    const Fvector down{0.f, -1.f, 0.f};
    collide::rq_result ground;
    return {Level().ObjectSpace.RayPick(chest + ahead * over_the_edge, down, chest.y - actor.Position().y + deepest,
                solid, ground, &actor) &&
        ground.range - (chest.y - actor.Position().y) > fall_to(body.GetMinCrashSpeed())};
}

// He stands with a weapon at a corner: a wall before him and room beside it.
ui::LessonFact is_at_corner(CActor& actor)
{
    if (!actor.inventory().ActiveItem() || actor.AnyMove())
        return {};
    const Fvector eyes = Device.vCameraPosition;
    Fvector ahead = Device.vCameraDirection;
    ahead.y = 0.f;
    if (ahead.magnitude() < g_corner->looks_along)
        return {};
    ahead.normalize();
    if (!is_wall(eyes, ahead, g_corner->wall_within))
        return {};
    Fvector aside;
    aside.crossproduct(Fvector().set(0.f, 1.f, 0.f), ahead);
    for (const float side : {-g_corner->aside, g_corner->aside})
    {
        const Fvector to = Fvector(aside).mul(side);
        if (!is_wall(eyes, Fvector(to).normalize(), std::abs(side)) && !is_wall(Fvector(eyes).add(to), ahead, g_corner->room))
            return {true};
    }
    return {};
}

ui::LessonFact looks_through_optics(CActor& actor)
{
    const auto* const weapon = smart_cast<const CWeapon*>(actor.inventory().ActiveItem());
    return {weapon && weapon->IsZoomed() && weapon->IsScopeAttached()};
}

ui::LessonFact is_among_things(CActor& actor)
{
    if (!psActorFlags.test(AF_MULTI_ITEM_PICKUP))
        return {};
    static xr_vector<ISpatial*> near_him;
    near_him.clear();
    const Fvector within = Fvector().set(g_things->within, g_things->within, g_things->within);
    g_pGamePersistent->SpatialSpace.q_box(near_him, STYPE_COLLIDEABLE, actor.Position(), within);
    const auto things = std::ranges::count_if(near_him, [](ISpatial* spatial)
    {
        IGameObject* const object = spatial->dcast_GameObject();
        const CInventoryItem* const item = object ? object->cast_inventory_item() : nullptr;
        return item && !object->H_Parent() && !object->getDestroy() && object->getVisible() && item->Useful() &&
            item->CanTake();
    });
    return {things >= ptrdiff_t(g_things->many)};
}

ui::LessonFact holds_use(CActor&)
{
    static float since = -1.f;
    if (!is_pressed(kUSE))
        since = -1.f;
    else if (since < 0.f)
        since = Device.fTimeGlobal;
    return {since >= 0.f && Device.fTimeGlobal - since > g_facts->held_long};
}

ui::LessonFact looks_at_burden(CActor& actor)
{
    if (actor.AreHandsBusy())
        return {};
    if (CGameObject* const object = actor.focus().Object(); object && !object->nonscript_usable())
        return {};
    const collide::rq_result pointed = actor.focus().Ray();
    const auto* const object = smart_cast<CPhysicsShellHolder*>(pointed.O);
    return {object && pointed.range <= g_use_key->arm_reach && object->CanBeCarried()};
}

ui::LessonFact is_sneaking(CActor& actor)
{
    const u32 moves = actor.MovingState();
    return {(moves & mcCrouch) && (moves & mcAnyMove) && !(moves & mcAccel)};
}

// Hurt, with a medicine in a quick slot.
ui::LessonFact is_wounded(CActor& actor)
{
    if (actor.GetfHealth() > g_facts->wounded_health && actor.conditions().BleedingSpeed() < g_facts->wounded_bleeding)
        return {};
    static constexpr pcstr heals[] = {
        "eat_health", ef_boosters_section_names[eBoostHpRestore], ef_boosters_section_names[eBoostBleedingRestore]};
    const int action = quick_slot_with(actor, [](const shared_str& section)
    {
        return std::ranges::any_of(heals,
            [&](pcstr line) { return pSettings->read_if_exists<float>(section, line, 0.f) > 0.f; });
    });
    return {action >= 0, action};
}

// With a dosimeter in a quick slot; that there is radiation is told by a measurement only.
ui::LessonFact has_dosimeter(CActor& actor)
{
    const int action =
        quick_slot_with(actor, [](const shared_str& section) { return section == g_player->dosimeter; });
    return {action >= 0, action};
}

CTorch* torch_of(CActor& actor) { return smart_cast<CTorch*>(actor.inventory().ItemFromSlot(TORCH_SLOT)); }

ui::LessonFact is_in_the_dark(CActor& actor)
{
    const CTorch* const torch = torch_of(actor);
    return {torch && !torch->Shines() && actor.renderable_ROS()->get_luminocity() < g_facts->too_dark};
}

bool is_wheel_open()
{
    const CGameUI* const game = CurrentGameUI();
    return game && game->WeaponWheel() && game->WeaponWheel()->Opened();
}

struct SLessonFact
{
    pcstr name;
    ui::LessonFact (*ask)(CActor& actor);
};
// What a row of ui_lessons.xml may name in `when` and `learnt`.
constexpr SLessonFact lesson_facts[] = {
    {"drop", is_at_drop},
    {"rolling", [](CActor& actor) { return ui::LessonFact{actor.IsFallRolling()}; }},
    {"climbing", [](CActor& actor) { return ui::LessonFact{actor.IsClimbing()}; }},
    {"obstacle", [](CActor& actor) { return ui::LessonFact{actor.HasObstacleAhead()}; }},
    {"vaulting", [](CActor& actor) { return ui::LessonFact{actor.IsVaulting() && !actor.IsKilling()}; }},
    {"may_slide", [](CActor& actor) { return ui::LessonFact{actor.MaySlide()}; }},
    {"sliding", [](CActor& actor) { return ui::LessonFact{actor.IsSliding()}; }},
    {"two_weapons", [](CActor& actor)
        {
            const CInventory& things = actor.inventory();
            return ui::LessonFact{things.ItemFromSlot(INV_SLOT_2) && things.ItemFromSlot(INV_SLOT_3)};
        }},
    {"wheel", [](CActor&) { return ui::LessonFact{is_wheel_open()}; }},
    {"corner", is_at_corner},
    {"leaning", [](CActor& actor) { return ui::LessonFact{(actor.MovingState() & mcLookout) != 0}; }},
    {"optics", looks_through_optics},
    {"steady_aim", [](CActor& actor)
        { return ui::LessonFact{looks_through_optics(actor).so && is_pressed(kSPRINT_TOGGLE)}; }},
    {"many_things", is_among_things},
    {"taking_all", [](CActor& actor) { return ui::LessonFact{holds_use(actor).so && is_among_things(actor).so}; }},
    {"burden", looks_at_burden},
    {"carrying", [](CActor& actor)
        { return ui::LessonFact{actor.character_physics_support()->movement()->PHCapture() != nullptr}; }},
    {"sneaking", is_sneaking},
    {"slow_walk", [](CActor& actor)
        { return ui::LessonFact{(actor.MovingState() & mcAccel) && (actor.MovingState() & mcAnyMove)}; }},
    {"wounded", is_wounded},
    {"dosimeter", has_dosimeter},
    {"dark", is_in_the_dark},
    {"torch", [](CActor& actor)
        {
            const CTorch* const torch = torch_of(actor);
            return ui::LessonFact{torch && torch->Shines()};
        }},
};

ui::LessonFact tell_fact(const shared_str& name)
{
    CActor* const actor = learner();
    if (!actor)
        return {};
    if (strchr(name.c_str(), '.'))
    {
        luabind::functor<bool> ask;
        return {GEnv.ScriptEngine->functor(name.c_str(), ask) && ask()};
    }
    const auto it = std::ranges::find_if(lesson_facts,
        [&](const SLessonFact& fact) { return !xr_strcmp(name.c_str(), fact.name); });
    return it != std::end(lesson_facts) ? it->ask(*actor) : ui::LessonFact{};
}

bool is_in_view()
{
    CGameUI* const game = CurrentGameUI();
    if (!game || !learner() || !psHUD_Flags.test(HUD_DRAW) || g_tutorial || g_tutorial2 || g_bDisableAllInput)
        return false;
    return game->GameIndicatorsShown() && !game->TopInputReceiver() && !game->TalkMenu->IsShown() &&
        !game->GetCustomStatic("hud_timer");
}

bool is_calm() { return is_in_view() && s_lessons_watch.Calm() && !is_wheel_open(); }
} // namespace

void sources::attach_lessons()
{
    ui::Lessons& lessons = ui::lessons();
    lessons.fact.Set(tell_fact);
    lessons.calm.Set(is_calm);
    lessons.in_view.Set(is_in_view);
    lessons.pressed.Set(is_pressed);
    lessons.Load();
    s_lessons_watch.Reset();
    GameFrame::windows.Add(&s_lessons_watch);
}

void sources::detach_lessons()
{
    GameFrame::windows.Remove(&s_lessons_watch);
    ui::Lessons& lessons = ui::lessons();
    lessons.fact.Set({});
    lessons.calm.Set({});
    lessons.in_view.Set({});
    lessons.pressed.Set({});
    lessons.card.Set(std::nullopt);
}
