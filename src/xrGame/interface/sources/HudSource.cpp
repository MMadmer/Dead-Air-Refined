// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "Words.h"
#include "interface/sources/HudSource.h"
#include "interface/sources/ItemsSource.h"
#include "interface/sources/SourceData.h"
#include "interface/sources/Sources.h"

#include "xrInterface/Model/Hud.h"

#include "alife/GameTaskDefs.h"
#include "alife/alife_storage_manager.h"
#include "alife/game_news.h"
#include "base/actor_defs.h"
#include "base/date_text.h"
#include "base/inventory_space.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "creature/ai/monsters/parts/unseen.h"
#include "interface/GameUI.h"
#include "interface/ui/UIInventoryUtilities.h"
#include "item/ActorHelmet.h"
#include "item/CustomOutfit.h"
#include "item/Grenade.h"
#include "item/Inventory.h"
#include "item/InventoryOwner.h"
#include "item/PDA.h"
#include "item/Weapon.h"
#include "item/inventory_item.h"
#include "level/Actor_Flags.h"
#include "level/GameTask.h"
#include "level/GametaskManager.h"
#include "object/GameObject.h"
#include "object/HudSound.h"
#include "object/Interaction.h"
#include "object/Level.h"
#include "object/PhysicsShellHolder.h"
#include "object/condition/Vitals.h"
#include "object/entity_alive.h"
#include "object/item_brief.h"
#include "object/relation_registry.h"
#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "player/InteractionFocus.h"
#include "player/QuickSlots.h"
#include "player/hazard_sense.h"
#include "player/named_boosters.h"
#include "Include/xrRender/Kinematics.h"
#include "xrCore/Tuning.h"
#include "xrEngine/Accessibility.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/ObjectRef.h"
#include "xrInterface/Stage/Narrator.h"
#include "xrXms/xms_interface.h"

namespace
{
struct HudSigns
{
    std::array<float, 2> bleeding, radiation;
    std::array<float, 3> worn, hunger;
    float weight_left;
    u32 asked_every;
    void Read(const Tuning::Section& in)
    {
        in(bleeding, "bleeding");
        in(radiation, "radiation");
        in(worn, "worn");
        in(hunger, "hunger");
        in(weight_left, "weight_left");
        in(asked_every, "asked_every");
    }
};
const Tuning::Table<HudSigns> g_signs{"engine_hud_signs"};

struct HudBody
{
    float hurt_from, hurt_most, bleeds_from, sticks, stick_slack;
    void Read(const Tuning::Section& in)
    {
        in(hurt_from, "hurt_from");
        in(hurt_most, "hurt_most");
        in(bleeds_from, "bleeds_from");
        in(sticks, "sticks", 1.f);
        in(stick_slack, "stick_slack");
    }
};
const Tuning::Table<HudBody> g_body{"engine_hud_body"};

// What the parts of the HUD were filled from the last time.
struct SHudSeen
{
    u32 slow{};      // the frame of what does not have to be asked every one
    u32 inventory{}; // the revision of the bag
    u32 texts{};
    float health{-1.f};
    u32 hurts{};
    u32 sector{u32(-1)};
    string32 quick[quick_slots_most]{};
    size_t quick_slots{};
    std::optional<ItemBrief> brief;
    u16 pointed{ui::ItemView::NoObject};
    u16 tip_object{ui::ItemView::NoObject};
    shared_str tip;
};
SHudSeen s_hud_seen;
xr_vector<ObjectRef<CGrenade>> s_hud_grenades;
HUD_SOUND_ITEM s_hud_contact_sound;

float s_measured_dose = -1.f;
shared_str s_measured_when;

float hud_hundredth(float value) { return std::round(value * 100.f) * 0.01f; }

CActor* hud_actor() { return g_pGameLevel ? smart_cast<CActor*>(Level().CurrentViewEntity()) : nullptr; }

// ---- the body

ui::HudDegree hud_degree(float value, const std::array<float, 2>& from)
{
    if (fis_zero(value, EPS))
        return ui::HudDegree::None;
    return value < from[0] ? ui::HudDegree::Low : value < from[1] ? ui::HudDegree::Middle : ui::HudDegree::High;
}

ui::HudDegree hud_worn(const CInventoryItem* item)
{
    const float condition = item ? item->GetCondition() : 1.f;
    const auto& [low, middle, high] = g_signs->worn;
    if (condition >= low)
        return ui::HudDegree::None;
    return condition > middle ? ui::HudDegree::Low : condition > high ? ui::HudDegree::Middle : ui::HudDegree::High;
}

ui::HudDegree hud_weapon_worn(const CInventory& inventory)
{
    const u16 slot = inventory.GetActiveSlot();
    const CWeapon* const weapon =
        slot == INV_SLOT_2 || slot == INV_SLOT_3 ? smart_cast<const CWeapon*>(inventory.ItemFromSlot(slot)) : nullptr;
    if (!weapon)
        return ui::HudDegree::None;
    const float condition = weapon->GetCondition();
    const float from = weapon->GetMisfireStartCondition(), to = weapon->GetMisfireEndCondition();
    if (condition >= from)
        return ui::HudDegree::None;
    return condition > (from + to) / 2.f ? ui::HudDegree::Low : condition > to ? ui::HudDegree::Middle : ui::HudDegree::High;
}

ui::HudDegree hud_hunger(const CActorCondition& conditions)
{
    const float satiety = conditions.GetSatiety(), critical = conditions.hunger().critical;
    const float left = (satiety - critical) / (satiety >= critical ? 1.f - critical : critical);
    const auto& [low, middle, high] = g_signs->hunger;
    if (left > low)
        return ui::HudDegree::None;
    return left > middle ? ui::HudDegree::Low : left > high ? ui::HudDegree::Middle : ui::HudDegree::High;
}

void fill_hud_signs(const CActor& actor, const CActorCondition& conditions)
{
    const CInventory& inventory = actor.inventory();
    std::array<ui::HudDegree, size_t(ui::HudSign::Count)> signs{};
    const auto say = [&signs](ui::HudSign sign, ui::HudDegree degree) { signs[size_t(sign)] = degree; };

    say(ui::HudSign::Bleeding, hud_degree(conditions.BleedingSpeed(), g_signs->bleeding));
    say(ui::HudSign::Radiation, hud_degree(conditions.GetRadiation(), g_signs->radiation));
    say(ui::HudSign::Hunger, hud_hunger(conditions));
    say(ui::HudSign::Weapon, hud_weapon_worn(inventory));
    say(ui::HudSign::Helmet, hud_worn(smart_cast<const CHelmet*>(inventory.ItemFromSlot(HELMET_SLOT))));
    say(ui::HudSign::Outfit, hud_worn(smart_cast<const CCustomOutfit*>(inventory.ItemFromSlot(OUTFIT_SLOT))));

    const float weight = inventory.TotalWeight(), most = actor.MaxWalkWeight();
    if (weight >= most - g_signs->weight_left)
        say(ui::HudSign::Weight, weight > most ? ui::HudDegree::High : ui::HudDegree::Middle);
    ui::hud().signs = signs;
}

std::optional<ui::HudBoost> hud_boost(EBoostParams type)
{
    switch (type)
    {
    case eBoostHpRestore: return ui::HudBoost::Health;
    case eBoostPowerRestore: return ui::HudBoost::Power;
    case eBoostRadiationRestore: return ui::HudBoost::Dose;
    case eBoostBleedingRestore: return ui::HudBoost::Wound;
    case eBoostMaxWeight: return ui::HudBoost::Weight;
    case eBoostRadiationImmunity:
    case eBoostRadiationProtection: return ui::HudBoost::Radiation;
    case eBoostTelepaticImmunity:
    case eBoostTelepaticProtection: return ui::HudBoost::Psi;
    case eBoostChemicalBurnImmunity:
    case eBoostChemicalBurnProtection: return ui::HudBoost::Chemical;
    default: return std::nullopt;
    }
}

int seconds_left(const SBooster& booster) { return std::max(iCeil(booster.fBoostTime), 0); }

xr_vector<ui::HudNamedBoost> hud_named_boosts(const CActorCondition& conditions)
{
    xr_vector<ui::HudNamedBoost> boosts;
    for (const vitals::NamedMedicine& one : conditions.NamedMedicines())
    {
        if (const XMS::BoosterRow* const row = named_boosters::declared(one.name.c_str()))
            boosts.push_back({one.name, row->icon.c_str(), iCeil(one.left), iCeil(one.whole)});
    }
    return boosts;
}

void fill_hud_body(const CActor& actor, const CActorCondition& conditions)
{
    ui::Hud& hud = ui::hud();
    const float loss = g_body->hurt_from;
    const float health = actor.GetfHealth(), was = std::exchange(s_hud_seen.health, health);
    const u32 hurts = conditions.Hurts(), known = std::exchange(s_hud_seen.hurts, hurts);
    if (hurts > known || was - health > loss)
        hud.hurts = hud.hurts + 1;
    // One who is hurt is never told to be whole.
    hud.health = health < 1.f - loss ? std::min(hud_hundredth(health), g_body->hurt_most) : hud_hundredth(health);
    hud.stamina = hud_hundredth(conditions.GetPower());
    hud.winded = conditions.IsCantSprint();
    hud.radiation = hud_hundredth(conditions.GetRadiation());
    hud.needle = hud_hundredth(actor.hazards().Radiation());
    hud.bleeds = conditions.BleedingSpeed() > g_body->bleeds_from;
    const CCustomOutfit* const outfit = actor.GetOutfit();
    hud.armor = outfit ? hud_hundredth(outfit->GetCondition()) : -1.f;
    hud.invincible = !!GodMode();

    std::array<ui::HudBoostView, size_t(ui::HudBoost::Count)> boosts;
    for (const auto& [type, booster] : conditions.GetCurBoosterInfluences())
    {
        const auto boost = hud_boost(booster.m_type);
        // of two that share a sign the longer one is told
        if (ui::HudBoostView* const shown = boost ? &boosts[size_t(*boost)] : nullptr; shown && shown->left < seconds_left(booster))
            *shown = {seconds_left(booster), iCeil(booster.fBoostWhole)};
    }
    hud.boosts = boosts;
    hud.named_boosts = hud_named_boosts(conditions);

    static_assert(size_t(ui::HudHazard::Count) == HazardSense::SHOWN && ALife::infl_rad == 0 && ALife::infl_fire == 1 &&
        ALife::infl_acid == 2 && ALife::infl_psi == 3);
    std::array<ui::HudHazardView, size_t(ui::HudHazard::Count)> hazards{};
    for (size_t i = 0; i < hazards.size(); ++i)
    {
        const HazardSense::Reading& reading = actor.hazards().Get(ALife::EInfluenceType(i));
        hazards[i] = {ui::HudDegree(reading.level), reading.scripted};
    }
    hud.hazards = hazards;
}
static_assert(int(hazard::Level::None) == int(ui::HudDegree::None) && int(hazard::Level::Danger) == int(ui::HudDegree::High));

// ---- what he has

void fill_hud_weapon(const CInventory& inventory)
{
    const CInventoryItem* const item = inventory.ActiveItem();
    std::optional<ItemBrief> brief;
    // A weapon released under the hands (the arena takes its gun back as the fight ends) is not shown.
    if (item && item->m_pInventory && !item->object().getDestroy())
        brief = item->Brief();
    if (brief == s_hud_seen.brief)
        return;

    static_assert(ItemBrief::NONE == ui::HudWeapon::None && ItemBrief::UNLIMITED == ui::HudWeapon::Unlimited);
    std::optional<ui::HudWeapon> weapon;
    if (brief)
    {
        weapon.emplace();
        const std::optional<ui::HudWeapon>& was = ui::hud().weapon;
        const bool same_icon = was && s_hud_seen.brief && s_hud_seen.brief->icon == brief->icon;
        if (same_icon)
            weapon->icon = was->icon;
        else if (brief->icon.size())
            weapon->icon = ui::items().of_section(brief->icon);
        weapon->rounds = brief->rounds;
        weapon->total = brief->total;
        weapon->kinds = brief->kinds;
        weapon->kind = brief->kind;
        weapon->burst = brief->burst;
        weapon->grenades = brief->grenades;
        weapon->launcher = brief->launcher;
        weapon->jammed = brief->jammed;
    }
    s_hud_seen.brief = std::move(brief);
    ui::hud().weapon = weapon;
}

void fill_hud_things(const CInventory& inventory)
{
    static_assert(sizeof(s_hud_seen.quick) == sizeof(g_quick_use_slots));
    if (s_hud_seen.inventory == inventory.Revision() && s_hud_seen.texts == CStringTable::Revision() &&
        s_hud_seen.quick_slots == QuickSlots::Count() &&
        !std::memcmp(s_hud_seen.quick, g_quick_use_slots, sizeof(g_quick_use_slots)))
        return;
    s_hud_seen.inventory = inventory.Revision();
    std::memcpy(s_hud_seen.quick, g_quick_use_slots, sizeof(g_quick_use_slots));

    s_hud_seen.quick_slots = QuickSlots::Count();

    xr_vector<ui::QuickSlotView> quick(s_hud_seen.quick_slots);
    for (size_t i = 0; i < quick.size(); ++i)
    {
        ui::QuickSlotView& slot = quick[i];
        slot.index = u8(i);
        if (!g_quick_use_slots[i][0])
            continue;
        slot.section = g_quick_use_slots[i];
        slot.count = inventory.QuickCount(slot.section);
        // The one the key will use: a bottle with as much left in it.
        const CInventoryItem* const next = inventory.GetQuick(slot.section);
        if (auto view = next ? ui::items().of(next->object().ID()) : ui::items().of_section(slot.section))
            slot.item = std::move(*view);
    }
    ui::hud().quick.Set(std::move(quick));

    xr_vector<ui::ItemView> belt;
    for (const CInventoryItem* item : inventory.m_belt)
        if (auto view = ui::items().of(item->object().ID()))
            belt.push_back(std::move(*view));
    ui::hud().belt.Set(std::move(belt));
}

// ---- what is before him

struct HudTips
{
    struct Tip
    {
        shared_str words;
        ui::HudAct act{};
        bool refused{}, drag{};
    };
    xr_vector<Tip> tips;

    void Read(const Tuning::Section& in)
    {
        static constexpr std::array<pcstr, 12> acts{"words", "take", "search", "talk", "door", "locked", "skin", "no_knife", "drive",
            "sleep", "fire", "switch"};
        static_assert(acts.size() == size_t(ui::HudAct::Switch) + 1);
        in.each([&](const pcstr id, pcstr) {
            xr_vector<shared_str> says;
            in(says, id);
            Tip& tip = tips.emplace_back();
            tip.words = id;
            for (const shared_str& word : says)
            {
                if (!xr_strcmp(word, "refused"))
                    tip.refused = true;
                else if (!xr_strcmp(word, "drag"))
                    tip.drag = true;
                else
                    tip.act = sources::enumerator<ui::HudAct>(in, id, word, acts).value_or(ui::HudAct::None);
            }
        });
    }
};
const Tuning::Table<HudTips> g_tips{"engine_hud_tips"};

struct SHudTipWords
{
    u32 texts{};
    xr_vector<shared_str> words;
};
SHudTipWords s_hud_tip_words;

const HudTips::Tip* hud_tip(const shared_str& said, const shared_str& text)
{
    const xr_vector<HudTips::Tip>& tips = g_tips->tips;
    xr_vector<shared_str>& words = s_hud_tip_words.words;
    if (s_hud_tip_words.texts != CStringTable::Revision() || words.size() != tips.size())
    {
        s_hud_tip_words.texts = CStringTable::Revision();
        words.clear();
        for (const HudTips::Tip& tip : tips)
            words.push_back(StringTable().translate(tip.words));
    }
    for (size_t i = 0; i < tips.size(); ++i)
        if (!xr_strcmp(said, tips[i].words) || words[i] == text)
            return &tips[i];
    return nullptr;
}

// A window has the keys: what lies in front of the eyes is not acted upon, and is not named over it.
bool eyes_on_window() { return CurrentGameUI() && CurrentGameUI()->TopInputReceiver(); }

void fill_hud_tip(CActor& actor)
{
    ui::Hud& hud = ui::hud();
    const InteractionFocus& focus = actor.focus();
    CGameObject* const object = focus.Object();
    // The key of use waits until his hands are free.
    const shared_str said = eyes_on_window() || actor.HandsBusy() ? shared_str() : focus.Tip();
    const u16 id = object ? object->ID() : ui::ItemView::NoObject;
    if (s_hud_seen.tip_object != id || s_hud_seen.tip != said || s_hud_seen.texts != CStringTable::Revision())
    {
        s_hud_seen.tip_object = id;
        s_hud_seen.tip = said;

        ui::HudTip tip;
        if (object && said.size())
        {
            tip.object = id;
            tip.text = StringTable().translate(said);
            if (const HudTips::Tip* const known = hud_tip(said, tip.text))
            {
                tip.act = known->act;
                tip.refused = known->refused;
                const auto* const body = smart_cast<const CPhysicsShellHolder*>(object);
                tip.drag_key = known->drag && body && body->CanBeCarried() ? CActor::CarryKey : 0;
            }
            else if (object->interaction(actor).kind == Interaction::Kind::Seat)
                tip.act = ui::HudAct::Drive;
        }
        hud.tip = tip;
    }
    hud.kills = !eyes_on_window() && actor.MayKillByKnife();

    const CInventoryItem* const item = focus.Item();
    const u16 pointed = item ? item->object().ID() : ui::ItemView::NoObject;
    if (s_hud_seen.pointed != pointed)
    {
        s_hud_seen.pointed = pointed;
        hud.pointed = item ? ui::items().of(pointed) : std::nullopt;
    }
}

void fill_hud_aim(CActor& actor)
{
    if (eyes_on_window())
    {
        ui::hud().aim = ui::HudAim{};
        return;
    }
    const collide::rq_result seen = actor.focus().Ray();
    ui::HudAim aim;
    if (psHUD_Flags.test(HUD_CROSSHAIR_DIST))
        aim.metres = iFloor(seen.range + 0.5f);

    IGameObject* const pointed = psHUD_Flags.test(HUD_INFO) ? seen.O : nullptr;
    CEntityAlive* const alive = smart_cast<CEntityAlive*>(pointed);
    if (alive && alive->g_Alive() && !alive->IsGhost())
    {
        const CBaseMonster* const creature = pointed->cast_base_monster();
        if (creature)
        {
            if (pointed->getVisible() || creature->part<Unseen>())
                aim.relation = ui::HudRelation::Enemy;
        }
        else if (CInventoryOwner* const person = smart_cast<CInventoryOwner*>(alive); person && pointed->getVisible())
        {
            switch (RELATION_REGISTRY().GetRelationType(person, &actor))
            {
            case ALife::eRelationTypeEnemy: aim.relation = ui::HudRelation::Enemy; break;
            case ALife::eRelationTypeNeutral: aim.relation = ui::HudRelation::Neutral; break;
            case ALife::eRelationTypeFriend: aim.relation = ui::HudRelation::Friend; break;
            default: break;
            }
            // Who can be spoken with is known by name.
            const ui::HudTip& tip = ui::hud().tip;
            if (tip.object == pointed->ID() && tip.act == ui::HudAct::Talk)
                aim.name = StringTable().translate(person->Name());
        }
    }
    ui::hud().aim = aim;
}

// ---- where he is and what he has to do

ui::HudStepState hud_step_state(const SGameTaskObjective& step, bool active)
{
    switch (step.GetTaskState())
    {
    case eTaskStateCompleted: return ui::HudStepState::Done;
    case eTaskStateFail: return ui::HudStepState::Failed;
    default: return active ? ui::HudStepState::Now : ui::HudStepState::Ahead;
    }
}

void fill_hud_tasks()
{
    ui::Hud& hud = ui::hud();
    if (!hud.tasks_shown)
    {
        hud.tasks.Clear();
        return;
    }
    xr_vector<ui::HudTask> tasks;
    for (const ETaskType type : {eTaskTypeStoryline, eTaskTypeAdditional})
    {
        const CGameTask* const task = Level().GameTaskManager().ActiveTask(type);
        if (!task)
            continue;
        ui::HudTask& shown = tasks.emplace_back();
        shown.story = type == eTaskTypeStoryline;
        shown.title = ui::plain_words(task->m_Title);
        shown.text = ui::plain_words(task->m_Description);
        const TASK_OBJECTIVE_ID active = task->ActiveObjectiveIdx();
        for (TASK_OBJECTIVE_ID i = 1; i < task->GetObjectivesCount(); ++i)
        {
            const SGameTaskObjective& step = task->Objective(i);
            if (!step.m_hidden)
                shown.steps.push_back({ui::plain_words(step.m_Title), hud_step_state(step, i == active)});
        }
    }
    hud.tasks.Set(std::move(tasks));
}

void fill_hud_place(const CActor& actor)
{
    ui::Hud& hud = ui::hud();
    ui::HudMap place = hud.place;
    const CInifile& level = *g_pGameLevel->pLevel;
    if (place.level != Level().name())
    {
        place = {};
        place.level = Level().name();
        if (pGameIni->section_exist(place.level))
            place.zoom = pGameIni->read_if_exists<float>(place.level, "minimap_zoom", 1.f);
        else if (level.section_exist("minimap_zoom"))
            place.zoom = level.r_float("minimap_zoom", "value");
        s_hud_seen.sector = u32(-1);
    }
    if (s_hud_seen.sector != hud.sector)
    {
        s_hud_seen.sector = hud.sector;
        string32 sector;
        xr_sprintf(sector, "%u", s_hud_seen.sector);
        if (level.section_exist("sub_level_map") && level.line_exist("sub_level_map", sector))
        {
            const u8 storey = level.r_u8("sub_level_map", sector);
            place.storey = storey == u8(-1) ? -1 : int(storey);
        }
    }
    hud.place = place;
}

void fill_hud()
{
    ui::Hud& hud = ui::hud();
    CActor* const actor = hud_actor();
    hud.alive = actor && actor->g_Alive();
    hud.told = !!psHUD_Flags.test(HUD_DRAW_INFO);
    if (!hud.alive)
        return;

    const CActorCondition& conditions = actor->conditions();
    const CInventory& inventory = actor->inventory();
    fill_hud_body(*actor, conditions);
    fill_hud_weapon(inventory);
    fill_hud_things(inventory);
    fill_hud_tip(*actor);
    fill_hud_aim(*actor);
    fill_hud_tasks();
    fill_hud_place(*actor);
    hud.noise = iFloor(actor->m_snd_noise * 100.f);

    if (Device.dwFrame - s_hud_seen.slow >= g_signs->asked_every)
    {
        s_hud_seen.slow = Device.dwFrame;
        fill_hud_signs(*actor, conditions);
        CPda* const pda = actor->GetPDA();
        hud.contacts = pda ? pda->ActiveContactsNum() : 0;
        hud.clock = InventoryUtilities::GetGameTimeAsString(InventoryUtilities::etpTimeToMinutes);
    }
    s_hud_seen.texts = CStringTable::Revision();
}

// ---- news

struct HudNewsKinds
{
    struct Known
    {
        shared_str caption;
        ui::HudNewsKind kind{};
    };
    xr_vector<Known> known;

    void Read(const Tuning::Section& in)
    {
        static constexpr std::array<pcstr, 9> kinds{"message", "task_new", "task_changed", "task_done", "task_failed", "task_cancelled",
            "item", "money", "stash"};
        static_assert(kinds.size() == size_t(ui::HudNewsKind::Stash) + 1);
        in.each([&](const pcstr id, const pcstr kind) {
            known.push_back({id, sources::enumerator<ui::HudNewsKind>(in, id, kind, kinds).value_or(ui::HudNewsKind::Message)});
        });
    }
};
const Tuning::Table<HudNewsKinds> g_news_kinds{"engine_hud_news"};

ui::HudNewsKind hud_news_kind(const shared_str& said, const shared_str& caption)
{
    for (const HudNewsKinds::Known& news : g_news_kinds->known)
        if (!xr_strcmp(said, news.caption) || StringTable().translate(news.caption) == caption)
            return news.kind;
    return ui::HudNewsKind::Message;
}

// ---- the window of things

// Whole sticks of a bar, one let go only once the value has moved a good part of a stick past it: at full health a little
// radiation takes a sliver every frame and the regeneration gives it back every few.
float hud_steady_sticks(float value, float& shown)
{
    const float sticks = g_body->sticks;
    const float target = value * sticks;
    if (shown < 0.f || std::abs(target - shown) > g_body->stick_slack)
        shown = std::round(target);
    return shown / sticks;
}
float s_body_health = -1.f, s_body_satiety = -1.f;

float body_bone_armor(const CCustomOutfit& outfit, IKinematics& skeleton, const shared_str& bone)
{
    return outfit.GetBoneArmor(skeleton.LL_BoneID(bone));
}

void fill_body()
{
    ui::Body& body = ui::body();
    CActor* const actor = g_pGameLevel ? smart_cast<CActor*>(Level().CurrentEntity()) : nullptr;
    body.known = bool(actor);
    if (!actor)
        return;

    const auto& conditions = actor->conditions();
    body.satiety = hud_steady_sticks(conditions.GetSatiety(), s_body_satiety);
    body.health = hud_steady_sticks(conditions.GetHealth(), s_body_health);
    body.bleeding = hud_hundredth(conditions.BleedingSpeed());
    body.dose = ui::BodyDose{s_measured_dose, s_measured_when};
    body.radiation = hud_hundredth(conditions.GetRadiation());
    body.needle = hud_hundredth(actor->hazards().Radiation());

    CCustomOutfit* const outfit = actor->GetOutfit();
    CHelmet* const helmet = smart_cast<CHelmet*>(actor->inventory().ItemFromSlot(HELMET_SLOT));
    IKinematics* const skeleton = smart_cast<IKinematics*>(actor->Visual());

    const auto worn = [&](ALife::EHitType hit)
    {
        return (outfit ? outfit->GetDefHitTypeProtection(hit) : 0.f) + (helmet ? helmet->GetDefHitTypeProtection(hit) : 0.f) +
            actor->GetProtection_ArtefactsOnBelt(hit);
    };

    float bullet = actor->GetProtection_ArtefactsOnBelt(ALife::eHitTypeFireWound), strength = 0.f;
    if (outfit && skeleton)
    {
        strength = body_bone_armor(*outfit, *skeleton, sources::g_item_windows->body_bone);
        bullet += strength * outfit->GetCondition();
        if (!outfit->bIsHelmetAvaliable)
            bullet += body_bone_armor(*outfit, *skeleton, sources::g_item_windows->head_bone) * outfit->GetCondition();
    }
    if (helmet && skeleton)
        bullet += helmet->GetBoneArmor(skeleton->LL_BoneID(sources::g_item_windows->head_bone)) * helmet->GetCondition();
    body.armor = outfit ? hud_hundredth(outfit->GetCondition()) : 0.f;
    body.armor_strength = strength;

    std::array<float, size_t(ui::BodyShield::Count)> shields{};
    const auto say = [&shields](ui::BodyShield shield, float value, float most)
    { shields[size_t(shield)] = most > 0.f ? hud_hundredth(value / most) : 0.f; };
    say(ui::BodyShield::Fire, worn(ALife::eHitTypeBurn), conditions.GetZoneMaxPower(ALife::eHitTypeBurn));
    say(ui::BodyShield::Radiation, worn(ALife::eHitTypeRadiation) + conditions.Boosted(eBoostRadiationProtection),
        conditions.GetZoneMaxPower(ALife::eHitTypeRadiation));
    say(ui::BodyShield::Acid, worn(ALife::eHitTypeChemicalBurn) + conditions.Boosted(eBoostChemicalBurnProtection),
        conditions.GetZoneMaxPower(ALife::eHitTypeChemicalBurn));
    say(ui::BodyShield::Psi, worn(ALife::eHitTypeTelepatic) + conditions.Boosted(eBoostTelepaticProtection),
        conditions.GetZoneMaxPower(ALife::eHitTypeTelepatic));
    say(ui::BodyShield::Wound, worn(ALife::eHitTypeWound), conditions.GetMaxWoundProtection());
    say(ui::BodyShield::Shock, worn(ALife::eHitTypeShock), conditions.GetZoneMaxPower(ALife::eHitTypeShock));
    say(ui::BodyShield::Bullet, bullet, conditions.GetMaxFireWoundProtection());
    say(ui::BodyShield::Power, actor->GetRestoreSpeed(ALife::ePowerRestoreSpeed), conditions.GetMaxPowerRestoreSpeed());
    body.shields = shields;

    xr_vector<ui::ItemFact> effects;
    for (const auto& [type, booster] : conditions.GetCurBoosterInfluences())
    {
        auto fact = sources::boost_fact(booster.m_type, booster.fBoostValue);
        if (!fact || booster.fBoostTime <= 0.f)
            continue;
        fact->left = seconds_left(booster);
        fact->whole = iCeil(booster.fBoostWhole);
        effects.push_back(std::move(*fact));
    }
    // Shown by a layout that has a row of this name: a module adds it.
    for (const vitals::NamedMedicine& one : conditions.NamedMedicines())
    {
        const XMS::BoosterRow* const row = named_boosters::declared(one.name.c_str());
        if (!row || one.left <= 0.f)
            continue;
        xr_string words;
        if (!StringTable().TranslateIfId(row->caption, words))
            words = Utf8ToPage(row->caption);
        effects.push_back({.row = one.name, .name = words.c_str(), .left = iCeil(one.left), .whole = iCeil(one.whole)});
    }
    body.effects = std::move(effects);
}
} // namespace

void sources::tell_news(const GAME_NEWS_DATA& news)
{
    const auto words = [](const shared_str& text) { return text.size() ? StringTable().translate(text) : shared_str{}; };
    ui::HudNews told;
    told.caption = words(news.news_caption);
    told.text = words(news.news_text);
    told.texture = news.texture_name;
    told.time = InventoryUtilities::GetTimeAsString(news.receive_time, InventoryUtilities::etpTimeToMinutes);
    told.seconds = float(news.show_time) * 0.001f * g_accessibility.message_time;
    told.count = news.count;
    if (news.thing.size())
    {
        told.kind = ui::HudNewsKind::Item;
        told.item = ui::items().of_section(news.thing);
    }
    else
        told.kind = hud_news_kind(news.news_caption, told.caption);
    ui::narrator().Tell(told.caption.c_str(), told.text.c_str());
    ui::hud().Tell(std::move(told));
}

void sources::mark_grenade(CGrenade& grenade)
{
    for (const ObjectRef<CGrenade>& marked : s_hud_grenades)
        if (marked == &grenade)
            return;
    s_hud_grenades.emplace_back(&grenade);
}

void sources::turn_grenade_marks(const Fvector& around)
{
    std::erase_if(s_hud_grenades, [](const ObjectRef<CGrenade>& marked)
    {
        CGrenade* const grenade = marked;
        return !grenade || grenade->IsExploding();
    });
    xr_vector<ui::HudGrenade> grenades;
    grenades.reserve(s_hud_grenades.size());
    for (CGrenade* const grenade : s_hud_grenades)
    {
        Fvector to;
        grenade->Center(to);
        to.sub(around);
        grenades.push_back({grenade->ID(), to.getH()});
    }
    ui::hud().grenades.Set(std::move(grenades));
}

void measured_dose::set(float radiation, pcstr when)
{
    s_measured_dose = radiation;
    s_measured_when = when ? when : "";
}

float measured_dose::value() { return s_measured_dose; }
pcstr measured_dose::when() { return s_measured_when.size() ? s_measured_when.c_str() : ""; }

// Told by whoever looks for the player (visual_memory_manager.cpp, detection.cpp).
void SetActorVisibility(u16 who, float how_well) { ui::hud().SeenBy(who, how_well); }

void sources::attach_hud()
{
    s_hud_seen = {};
    s_hud_grenades.clear();
    s_body_health = s_body_satiety = -1.f;
    HUD_SOUND_ITEM::LoadSound("maingame_ui", "snd_new_contact", s_hud_contact_sound, SOUND_TYPE_IDLE);

    ui::Hud& hud = ui::hud();
    hud.ForgetSeen();
    hud.news.Clear();
    hud.hits.Clear();
    hud.sounds.Clear();
    hud.grenades.Clear();
    hud.quick.Clear();
    hud.belt.Clear();
    hud.weapon = std::nullopt;
    hud.pointed = std::nullopt;
    hud.tip = ui::HudTip{};
    hud.aim = ui::HudAim{};
    hud.place = ui::HudMap{};
    hud.sector = u32(-1);
    hud.tasks_shown = false;
    hud.holding = 0.f;
    hud.health_blink = clampr(pSettings->read_if_exists<float>("actor_condition", "hud_health_blink", 0.f), 0.f, 1.f);

    ui::HudCrosshair crosshair;
    crosshair.length = pSettings->r_float("hud_cursor", "cross_length");
    crosshair.nearest = pSettings->r_float("hud_cursor", "min_radius");
    crosshair.farthest = pSettings->r_float("hud_cursor", "max_radius");
    hud.crosshair = crosshair;

    hud.SetSource(fill_hud);
    hud.saving.Set([] { return CALifeStorageManager::save_in_flight(); });
    hud.crosshair_hidden.Set([] { return CurrentGameUI() && !CurrentGameUI()->CrosshairShown(); });
    ui::body().SetSource(fill_body);
}

void sources::detach_hud()
{
    ui::Hud& hud = ui::hud();
    hud.SetSource({});
    hud.alive = false;
    ui::body().SetSource({});
    ui::body().known = false;
    s_hud_grenades.clear();
    HUD_SOUND_ITEM::DestroySound(s_hud_contact_sound);
}

void sources::sound_contact()
{
    HUD_SOUND_ITEM::PlaySound(s_hud_contact_sound, Fvector().set(0.f, 0.f, 0.f), nullptr, true);
}
