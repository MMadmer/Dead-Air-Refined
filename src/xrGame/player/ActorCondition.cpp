#include "pch_script.h"
#include "player/ActorCondition.h"
#include "player/Actor.h"
#include "item/ActorEffector.h"
#include "item/Inventory.h"
#include "object/Level.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrEngine/game_object_space.h"
#include "Common/object_broker.h"
#include "item/Weapon.h"
#include "player/hazard_sense.h"
#include "player/named_boosters.h"
#include "xrCore/Tuning.h"

#include "item/PDA.h"
#include "xrUICore/Static/UIStatic.h"
#include "base/actor_defs.h"
#include "level/Actor_Flags.h"
#include "item/CameraEffector.h"
#include "base/combat/Damage.h"
#include "object/Entity.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "item/HandsDirector.h"
#include "base/Wound.h"
#include "base/named_function.h"
#include "base/tuned_number.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/env/Water.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Level.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "base/inventory_space.h"
#include "object/entity_alive.h"
#include "object/space_restrictor.h"

namespace
{
// configs\engine\player_condition.ltx
struct PlayerConditionData
{
    float exposure_over;
    float overweight_sprint_rate, overweight_sprint_power, overweight;
    float worn_every, around_every, around_owed;
    float danger_most, felt, burn_heard, blow_heard;

    void Read(const Tuning::Section& in)
    {
        in(exposure_over, "exposure_over", EPS);
        in(overweight_sprint_rate, "overweight_sprint_rate", 0.f, 1.f);
        in(overweight_sprint_power, "overweight_sprint_power", 0.f, 100.f);
        in(overweight, "overweight", EPS);
        in(worn_every, "worn_every");
        in(around_every, "around_every");
        in(around_owed, "around_owed");
        in(danger_most, "danger_most");
        in(felt, "felt");
        in(burn_heard, "burn_heard");
        in(blow_heard, "blow_heard");
    }
};
const Tuning::Table<PlayerConditionData> g_player_condition{"engine_player_condition"};

struct PlayerConditionEffectsData
{
    shared_str drunk, psy, dying;
    float drunk_from, psy_from, dying_from;

    void Read(const Tuning::Section& in)
    {
        in(drunk, "drunk");
        in(drunk_from, "drunk_from");
        in(psy, "psy");
        in(psy_from, "psy_from");
        in(dying, "dying");
        in(dying_from, "dying_from");
    }
};
const Tuning::Table<PlayerConditionEffectsData> g_player_condition_effects{"engine_player_condition_effects"};
} // namespace

BOOL GodMode()
{
    return psActorFlags.test(AF_GODMODE | AF_GODMODE_RT);
}

CActorCondition::CActorCondition(CActor* object) : inherited(object)
{
    VERIFY(object);
    m_object = object;
    m_condition_flags.zero();
    m_death_effector = nullptr;

    m_zone_max_power[ALife::infl_rad] = 1.0f;
    m_zone_max_power[ALife::infl_fire] = 1.0f;
    m_zone_max_power[ALife::infl_acid] = 1.0f;
    m_zone_max_power[ALife::infl_psi] = 1.0f;
    m_zone_max_power[ALife::infl_electra] = 1.0f;

    m_zone_danger[ALife::infl_rad] = 0.0f;
    m_zone_danger[ALife::infl_fire] = 0.0f;
    m_zone_danger[ALife::infl_acid] = 0.0f;
    m_zone_danger[ALife::infl_psi] = 0.0f;
    m_zone_danger[ALife::infl_electra] = 0.0f;
    m_f_time_affected = Device.fTimeGlobal;

    m_max_power_restore_speed = 0.0f;
    m_max_wound_protection = 0.0f;
    m_max_fire_wound_protection = 0.0f;
}

CActorCondition::~CActorCondition() { xr_delete(m_death_effector); }
void CActorCondition::LoadCondition(LPCSTR entity_section)
{
    inherited::LoadCondition(entity_section);

    LPCSTR section = READ_IF_EXISTS(pSettings, r_string, entity_section, "condition_sect", entity_section);

    m_fJumpPower = pSettings->r_float(section, "jump_power");
    m_fStandPower = pSettings->r_float(section, "stand_power");
    m_fWalkPower = pSettings->r_float(section, "walk_power");
    m_fJumpWeightPower = pSettings->r_float(section, "jump_weight_power");
    m_fWalkWeightPower = pSettings->r_float(section, "walk_weight_power");
    m_fOverweightWalkK = pSettings->r_float(section, "overweight_walk_k");
    m_fOverweightJumpK = pSettings->r_float(section, "overweight_jump_k");
    m_fSprintK = pSettings->r_float(section, "sprint_k");
    m_overweight_sprint_rate = tuned_number(
        *pSettings, section, "overweight_sprint_rate", g_player_condition->overweight_sprint_rate, 0.f, 1.f);
    m_overweight_sprint_power = tuned_number(
        *pSettings, section, "overweight_sprint_power", g_player_condition->overweight_sprint_power, 0.f, 100.f);

    //порог силы и здоровья меньше которого актер начинает хромать
    m_fLimpingHealthBegin = pSettings->r_float(section, "limping_health_begin");
    m_fLimpingHealthEnd = pSettings->r_float(section, "limping_health_end");
    R_ASSERT(m_fLimpingHealthBegin <= m_fLimpingHealthEnd);

    m_fLimpingPowerBegin = pSettings->r_float(section, "limping_power_begin");
    m_fLimpingPowerEnd = pSettings->r_float(section, "limping_power_end");
    R_ASSERT(m_fLimpingPowerBegin <= m_fLimpingPowerEnd);

    m_fCantWalkPowerBegin = pSettings->r_float(section, "cant_walk_power_begin");
    m_fCantWalkPowerEnd = pSettings->r_float(section, "cant_walk_power_end");
    R_ASSERT(m_fCantWalkPowerBegin <= m_fCantWalkPowerEnd);

    m_fCantSprintPowerBegin = pSettings->r_float(section, "cant_sprint_power_begin");
    m_fCantSprintPowerEnd = pSettings->r_float(section, "cant_sprint_power_end");
    R_ASSERT(m_fCantSprintPowerBegin <= m_fCantSprintPowerEnd);

    m_fPowerLeakSpeed = pSettings->r_float(section, "max_power_leak_speed");

    m_fV_Alcohol = pSettings->r_float(section, "alcohol_v");

    m_hunger.critical = clampr(pSettings->r_float(section, "satiety_critical"), 0.0f, 1.0f);
    m_hunger.satiety = pSettings->r_float(section, "satiety_v");
    m_hunger.health = pSettings->r_float(section, "satiety_health_v");
    m_needs.satiety_power = pSettings->r_float(section, "satiety_power_v");

    m_max_walk_weight = pSettings->r_float(section, "max_walk_weight");

    m_zone_max_power[ALife::infl_rad] = pSettings->read_if_exists<float>(section, "radio_zone_max_power", 1.0f);
    m_zone_max_power[ALife::infl_fire] = pSettings->read_if_exists<float>(section, "fire_zone_max_power", 1.0f);
    m_zone_max_power[ALife::infl_acid] = pSettings->read_if_exists<float>(section, "acid_zone_max_power", 1.0f);
    m_zone_max_power[ALife::infl_psi] = pSettings->read_if_exists<float>(section, "psi_zone_max_power", 1.0f);
    m_zone_max_power[ALife::infl_electra] = pSettings->read_if_exists<float>(section, "electra_zone_max_power", 1.0f);

    m_max_power_restore_speed = pSettings->read_if_exists<float>(section, "max_power_restore_speed", 1.0f);
    m_max_wound_protection = pSettings->read_if_exists<float>(section, "max_wound_protection", 1.0f);
    m_max_fire_wound_protection = pSettings->read_if_exists<float>(section, "max_fire_wound_protection", 1.0f);

    VERIFY(!fis_zero(m_zone_max_power[ALife::infl_rad]));
    VERIFY(!fis_zero(m_zone_max_power[ALife::infl_fire]));
    VERIFY(!fis_zero(m_zone_max_power[ALife::infl_acid]));
    VERIFY(!fis_zero(m_zone_max_power[ALife::infl_psi]));
    VERIFY(!fis_zero(m_zone_max_power[ALife::infl_electra]));
    VERIFY(!fis_zero(m_max_power_restore_speed));

    m_has_death_effect = pSettings->section_exist(g_player_condition_effects->dying);
}

float CActorCondition::GetZoneMaxPower(ALife::EInfluenceType type) const
{
    if (type < ALife::infl_rad || ALife::infl_electra < type)
    {
        return 1.0f;
    }
    return m_zone_max_power[type];
}

float CActorCondition::GetZoneMaxPower(ALife::EHitType hit_type) const
{
    if (hit_type == ALife::eHitTypeWound)
        return m_max_wound_protection;
    return GetZoneMaxPower(influence_of(hit_type));
}

vitals::Around CActorCondition::surroundings(const bool worn)
{
    static const float usual_pace = pSettings->read_if_exists<float>("alife", "normal_time_factor", 1.0f);
    const float pace = Level().GetGameTimeFactor();

    vitals::Around result = around();
    result.time_factor = pace;
    result.item_pace = fis_zero(pace) ? 1.f : usual_pace / pace;
    result.starves = CanBeHarmed() && !psActorFlags.test(AF_GODMODE_RT);
    if (worn)
    {
        object().CollectWorn(m_worn);
        result.worn = m_worn;
    }
    return result;
}

void CActorCondition::SoberUp()
{
    m_needs.alcohol = clampr(m_needs.alcohol + m_fV_Alcohol * m_fDeltaTime, 0.0f, 1.0f);
}

void CActorCondition::ShowEffects()
{
    const bool drunk = m_needs.alcohol > g_player_condition_effects->drunk_from && !GodMode();
    if (drunk != !!object().Cameras().GetCamEffector(ECamEffectorType(effAlcohol)))
    {
        if (drunk)
            AddEffector(m_object->Cameras(), effAlcohol, g_player_condition_effects->drunk,
                MakeDelegate<&CActorCondition::GetAlcohol>(this));
        else
            RemoveEffector(m_object->Cameras(), effAlcohol);
    }

    if (GodMode() || !m_psy_effect)
        return;
    const bool troubled = !fsimilar(GetPsyHealth(), 1.0f, g_player_condition_effects->psy_from);
    if (troubled != !!object().Cameras().GetPPEffector(EEffectorPPType(effPsyHealth)))
    {
        if (troubled)
            AddEffector(m_object->Cameras(), effPsyHealth, m_psy_effect, MakeDelegate<&CActorCondition::GetPsy>(this));
        else
            RemoveEffector(m_object->Cameras(), effPsyHealth);
    }
}

void CActorCondition::UpdateCondition()
{
    if (psActorFlags.test(AF_GODMODE_RT))
    {
        const vitals::Around around = surroundings(false);
        vitals::digest(m_body, m_needs, m_hunger, around, m_fDeltaTime);
        vitals::wear_off(m_needs, around, m_fDeltaTime);
        TellEnded();
        SoberUp();
        ShowEffects();
    }

    if (GodMode())
        return;
    if (!object().g_Alive())
        return;

    float base_weight = object().MaxCarryWeight();
    float cur_weight = object().inventory().TotalWeight();

    if (const u32 state = object().MovingState(); state & mcAnyMove)
        ConditionWalk(cur_weight / base_weight, state & mcSprint);
    else
        ConditionStand(cur_weight / base_weight);

    const float k_max_power = 1.0f + std::min(cur_weight, base_weight) / base_weight +
        std::max(0.0f, (cur_weight - base_weight) / g_player_condition->overweight);
    SetMaxPower(GetMaxPower() - m_fPowerLeakSpeed * m_fDeltaTime * k_max_power);

    SoberUp();
    ShowEffects();

    // A frame is a fraction of a step: only time that passed at once - a sleep, a skip by a script - is longer than two.
    if (m_fDeltaTime > g_living_body->long_step * 2.f)
    {
        vitals::pass_long(m_body, m_needs, m_nature, m_hunger, surroundings(true), m_fDeltaTime);
        // Consumed: neither what he wears nor a hit that steps the condition again may take it a second time.
        m_fDeltaTime = 0.f;
    }
    else
        vitals::pass(m_body, m_needs, m_nature, m_hunger, surroundings(false), m_fDeltaTime);
    TellEnded();

    UpdateTutorialThresholds();

    if (GetHealth() < g_player_condition_effects->dying_from && !m_death_effector && m_has_death_effect)
        m_death_effector = xr_new<CActorDeathEffector>(this, g_player_condition_effects->dying.c_str());
    if (m_death_effector && m_death_effector->IsActual())
    {
        m_death_effector->UpdateCL();

        if (!m_death_effector->IsActual())
            m_death_effector->Stop();
    }

    AffectDamage_InjuriousMaterialAndMonstersInfluence();
}

bool CActorCondition::Wear()
{
    if (m_worn_time < g_player_condition->worn_every)
    {
        m_worn_time += m_fDeltaTime;
        return false;
    }
    vitals::wear(m_body, m_needs, m_nature, surroundings(true), m_worn_time);
    m_worn_time = 0.f;
    return true;
}

void CActorCondition::DecayExposure()
{
    const float now = Device.fTimeGlobal;
    const float k = expf(-std::max(now - m_exposure_at, 0.f) / g_player_condition->exposure_over);
    m_exposure.radiation *= k;
    m_exposure.psy_health *= k;
    m_exposure.health *= k;
    m_exposure_at = now;
}

vitals::Forecast CActorCondition::ForecastTimeJump(
    float game_seconds, float satiety_add, float psy_add, float radiation_add)
{
    if (!object().g_Alive())
        return m_last_forecast = {.least_health = 0.f, .death_at = 0.f};
    if (GodMode())
        return m_last_forecast = {.least_health = GetHealth()};

    vitals::State body = m_body;
    vitals::Needs needs = m_needs;
    needs.satiety = clampr(needs.satiety + satiety_add, 0.f, 1.f);
    body.pending.psy_health += psy_add;
    body.pending.radiation += radiation_add;

    // It is told by a real second, and a game second is a part of one.
    DecayExposure();
    const float by_game_second =
        1.f / g_player_condition->exposure_over / std::max(Level().GetGameTimeFactor(), 1e-3f);
    const vitals::Exposure exposure{m_exposure.radiation * by_game_second, m_exposure.psy_health * by_game_second,
        m_exposure.health * by_game_second};

    m_last_forecast = vitals::forecast(
        std::move(body), std::move(needs), m_nature, m_hunger, surroundings(true), exposure, game_seconds);
    return m_last_forecast;
}

void CActorCondition::AffectDamage_InjuriousMaterialAndMonstersInfluence()
{
    const float one = g_player_condition->around_every;
    float tg = Device.fTimeGlobal;
    if (m_f_time_affected + one > tg)
    {
        return;
    }

    clamp(m_f_time_affected, tg - (one * g_player_condition->around_owed), tg);

    float psy_influence = 0;
    float fire_influence = 0;
    float radiation_influence = 0.0f;

    // Add Radiation and Psy Level from Monsters
    CPda* const pda = m_object->GetPDA();

    if (pda)
    {
        using monsters = xr_vector<IGameObject*>;

        for (monsters::const_iterator it = pda->feel_touch.begin(); it != pda->feel_touch.end(); ++it)
        {
            CEntityAlive* const creature = *it ? (*it)->cast_entity_alive() : nullptr;
            if (!creature || !creature->g_Alive())
                continue;

            const auto [psy, radiation, fire] = creature->aura();
            psy_influence += psy;
            radiation_influence += radiation;
            fire_influence += fire;
        }
    }

    const float material_radiation = GetInjuriousMaterialDamage();
    const struct
    {
        ALife::EHitType type;
        float value;
        u16 bone;

    } hits[] = {{ALife::eHitTypeRadiation, radiation_influence * one, BI_NONE},
        {ALife::eHitTypeTelepatic, psy_influence * one, BI_NONE},
        {ALife::eHitTypeBurn, fire_influence * one, BI_NONE},
        {ALife::eHitTypeRadiation, material_radiation * one, u16(Actor()->m_spine)}};

    while (m_f_time_affected + one < tg)
    {
        m_f_time_affected += one;

        for (size_t i = 0; i < sizeof(hits) / sizeof(hits[0]); ++i)
        {
            const float damage = hits[i].value;
            const ALife::EHitType type = hits[i].type;

            if (damage > EPS)
            {
                SHit HDS = SHit(damage,
                    //.								0.0f,
                    Fvector().set(0, 1, 0), nullptr, hits[i].bone, Fvector().set(0, 0, 0), 0.0f, type, 0.0f, false);

                Level().Post(GameEvent::Hit(m_object->ID(), HDS));
            }

        } // for

    } // while
}

#include "object/CharacterPhysicsSupport.h"
#include "object/PHMovementControl.h"
#include "object/da_water_actor.h"
float CActorCondition::GetInjuriousMaterialDamage()
{
    CPHMovementControl* mc = m_object->character_physics_support()->movement();
    const u16 mat_injurios = mc->injurious_material_idx();
    if (mat_injurios == GAMEMTL_NONE_IDX)
        return 0.0f;

    const SGameMtl* mtl = GMLib.GetMaterialByIdx(mat_injurios);
    if (!mtl)
        return 0.0f;

    float dose = mtl->fInjuriousSpeed;

    // Standing in radioactive water is not a switch. The dose follows how much of you is in it
    // and how hard you are stirring it up - ankle-deep and neck-deep used to cost the same.
    // Only liquids are scaled: an acid floor has no depth to speak of and keeps the material's
    // own rate, and so does a level that ships without a baked water field.
    //
    // flLiquid and not the material name, and NOT materials\water_radiation despite what the
    // design says. Checked against the shipped gamemtl.xr: materials\water (id 11) is the one
    // that doses you - Passable|Liquid|Injurious, fInjuriousSpeed 0.40 - while
    // materials\water_radiation (id 96) carries neither flLiquid nor flInjurious and an
    // injurious speed of 0, so it has never delivered a single point of radiation and there is
    // nothing there to scale. flLiquid is also exactly what the field bake rasterises
    // (Level_load.cpp), so the gate and the depth it reads can never disagree.
    if (mtl->Flags.test(SGameMtl::flLiquid) && env::frame().water.map->Valid())
    {
        const SDaWaterActorCfg& cfg = da_water_actor_cfg();
        float k = cfg.rad_depth_floor +
            (1.f - cfg.rad_depth_floor) * clampr(mc->WaterDepth() / _max(cfg.rad_depth_ref, EPS_S), 0.f, 1.f);
        k += cfg.rad_move_bonus * clampr(mc->GetFlatVelocityActual() / _max(cfg.rad_move_speed, EPS_S), 0.f, 1.f);
        dose *= k;
    }
    return dose;
}

void CActorCondition::SetZoneDanger(float danger, ALife::EInfluenceType type)
{
    VERIFY(type != ALife::infl_max_count);
    m_zone_danger[type] = danger;
    clamp(m_zone_danger[type], 0.0f, 1.0f);
}

float CActorCondition::GetZoneDanger() const
{
    float sum = 0.0f;
    for (u8 i = 1; i < ALife::infl_max_count; ++i)
    {
        sum += m_zone_danger[i];
    }

    clamp(sum, 0.0f, g_player_condition->danger_most);
    return sum;
}

CWound* CActorCondition::ConditionHit(SHit* pHDS)
{
    if (GodMode())
        return nullptr;
    const vitals::Pending before = m_body.pending;
    CWound* wound = inherited::ConditionHit(pHDS);

    // A blow the outfit has stopped is felt as well when it would have hurt without one.
    const combat::Load bare{pHDS->damage(), pHDS->armor_piercing, pHDS->hit_type, pHDS->boneID};
    const bool of_the_body = combat::hit_kind(pHDS->hit_type).harm == combat::HitKind::Health;
    if (m_body.pending.health < before.health || (of_the_body && HarmOf(bare).health > g_player_condition->felt))
        ++m_hurts;

    // What the surroundings are doing to the actor: a field keeps doing it for as long as he stays,
    // and lying down there for the night is what the sleep forecast has to answer for. Radiation and
    // psy are fields whoever deals them; anything else only when an anomaly deals it.
    if (pHDS->hit_type == ALife::eHitTypeRadiation || pHDS->hit_type == ALife::eHitTypeTelepatic ||
        anomaly_of(pHDS->who))
    {
        DecayExposure();
        m_exposure.radiation += std::max(m_body.pending.radiation - before.radiation, 0.f);
        m_exposure.psy_health += std::max(before.psy_health - m_body.pending.psy_health, 0.f);
        m_exposure.health += std::max(before.health - m_body.pending.health, 0.f);
    }
    return wound;
}

float CActorCondition::PredictHealthLoss(float hit_power, ALife::EHitType hit_type, s16 element, float worn_share)
{
    combat::Load load{hit_power, 0.f, hit_type, u16(element), true, worn_share};
    HitOutfitEffect(load, false);
    return HarmOf(load).health;
}

void CActorCondition::PowerHit(float power, bool apply_outfit)
{
    m_body.power = clampr(m_body.power - (apply_outfit ? HitPowerEffect(power) : power), 0.f, 1.f);
}
// weight - "удельный" вес от 0..1
void CActorCondition::ConditionJump(float weight)
{
    float power = m_fJumpPower;
    power += m_fJumpWeightPower * weight * (weight > 1.f ? m_fOverweightJumpK : 1.f);
    m_body.power -= HitPowerEffect(power);
}

void CActorCondition::ConditionWalk(float weight, bool sprint)
{
    if (!sprint)
        return;

    float power = m_fWalkPower;
    power += m_fWalkWeightPower * weight * (weight > 1.f ? m_fOverweightWalkK : 1.f);

    const float maxWalkWeight = object().MaxWalkWeight();
    const float currentWeight = weight * object().MaxCarryWeight();
    float overweightFactor = (currentWeight - maxWalkWeight) * (maxWalkWeight * m_overweight_sprint_rate);
    clamp(overweightFactor, 0.f, 1.f);

    power *= m_fDeltaTime * (m_fSprintK + overweightFactor * m_overweight_sprint_power);
    m_body.power -= HitPowerEffect(power);
}

void CActorCondition::ConditionStand(float weight)
{
    float power = m_fStandPower;
    power *= m_fDeltaTime;
    m_body.power -= power;
}

bool CActorCondition::IsCantWalk() const
{
    if (m_body.power < m_fCantWalkPowerBegin)
        m_bCantWalk = true;
    else if (m_body.power > m_fCantWalkPowerEnd)
        m_bCantWalk = false;
    return m_bCantWalk;
}

bool CActorCondition::IsCantWalkWeight() const
{
    return !GodMode() && object().inventory().TotalWeight() > object().MaxWalkWeight();
}

bool CActorCondition::IsCantSprint() const
{
    if (m_body.power < m_fCantSprintPowerBegin)
        m_bCantSprint = true;
    else if (m_body.power > m_fCantSprintPowerEnd)
        m_bCantSprint = false;
    return m_bCantSprint;
}

bool CActorCondition::IsLimping() const
{
    if (m_body.power < m_fLimpingPowerBegin || GetHealth() < m_fLimpingHealthBegin)
        m_bLimping = true;
    else if (m_body.power > m_fLimpingPowerEnd && GetHealth() > m_fLimpingHealthEnd)
        m_bLimping = false;
    return m_bLimping;
}
extern bool g_bShowHudInfo;

void CActorCondition::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    save_data(m_needs.alcohol, output_packet);
    Flags16 flags = m_condition_flags;
    flags.set(eCantWalkWeight, IsCantWalkWeight());
    save_data(flags, output_packet);
    save_data(m_needs.satiety, output_packet);

    save_data(m_needs.taken.fHealth, output_packet);
    save_data(m_needs.taken.fPower, output_packet);
    save_data(m_needs.taken.fSatiety, output_packet);
    save_data(m_needs.taken.fRadiation, output_packet);
    save_data(m_needs.taken.fWoundsHeal, output_packet);
    save_data(m_needs.taken.fMaxPowerUp, output_packet);
    save_data(m_needs.taken.fAlcohol, output_packet);
    save_data(m_needs.taken.fTimeTotal, output_packet);
    save_data(m_needs.taken.fTimeCurrent, output_packet);

    output_packet.w_u8((u8)m_needs.medicines.size());
    for (const auto& [_, medicine] : m_needs.medicines)
    {
        output_packet.w_u8((u8)medicine.m_type);
        output_packet.w_float(medicine.fBoostValue);
        output_packet.w_float(medicine.fBoostTime);
    }
}

void CActorCondition::load(IReader& input_packet)
{
    inherited::load(input_packet);
    load_data(m_needs.alcohol, input_packet);
    load_data(m_condition_flags, input_packet);
    load_data(m_needs.satiety, input_packet);

    load_data(m_needs.taken.fHealth, input_packet);
    load_data(m_needs.taken.fPower, input_packet);
    load_data(m_needs.taken.fSatiety, input_packet);
    load_data(m_needs.taken.fRadiation, input_packet);
    load_data(m_needs.taken.fWoundsHeal, input_packet);
    load_data(m_needs.taken.fMaxPowerUp, input_packet);
    load_data(m_needs.taken.fAlcohol, input_packet);
    load_data(m_needs.taken.fTimeTotal, input_packet);
    load_data(m_needs.taken.fTimeCurrent, input_packet);

    u8 cntr = input_packet.r_u8();
    for (; cntr > 0; cntr--)
    {
        SBooster B;
        B.m_type = (EBoostParams)input_packet.r_u8();
        B.fBoostValue = input_packet.r_float();
        B.fBoostTime = B.fBoostWhole = input_packet.r_float();
        if (B.m_type >= eBoostMaxCount)
        {
            Msg("! The save holds a booster of type %u, which there is not: it is left out", u32(B.m_type));
            continue;
        }
        m_needs.medicines[B.m_type] = B;
    }
}

void CActorCondition::reinit()
{
    inherited::reinit();
    m_bLimping = false;
    m_needs.satiety = 1.f;

    m_psy_effect = nullptr;
    if (const shared_str level = Level().name(); level.size())
    {
        string512 of_level;
        const shared_str& usual = g_player_condition_effects->psy;
        strconcat(sizeof(of_level), of_level, usual.c_str(), "_", level.c_str());
        m_psy_effect = pSettings->section_exist(of_level) ? shared_str(of_level) : usual;
    }
}

void CActorCondition::ChangeAlcohol(float value) { m_needs.alcohol += value; }
void CActorCondition::ChangeSatiety(float value) { m_needs.satiety = clampr(m_needs.satiety + value, 0.0f, 1.0f); }

void CActorCondition::TellEnded()
{
    for (const shared_str& name : m_needs.ended)
        named_boosters::tell_end(name);
    m_needs.ended.clear();
}

bool CActorCondition::StartNamed(const vitals::NamedMedicine& medicine)
{
    const auto works = std::ranges::find(m_needs.named, medicine.name, &vitals::NamedMedicine::name);
    const bool begins = works == m_needs.named.end();
    if (begins)
        m_needs.named.push_back(medicine);
    else
        *works = medicine;
    return begins;
}

bool CActorCondition::StopNamed(const shared_str& name)
{
    const auto works = std::ranges::find(m_needs.named, name, &vitals::NamedMedicine::name);
    if (works == m_needs.named.end())
        return false;
    m_needs.named.erase(works);
    named_boosters::tell_end(name);
    return true;
}

void CActorCondition::WoundForEach(const luabind::functor<bool>& funct)
{
    for (CWound& wound : m_body.wounds)
    {
        if (funct(&wound))
            break;
    }
}

void CActorCondition::BoosterForEach(const luabind::functor<bool>& funct)
{
    for (const auto& influence : GetCurBoosterInfluences())
    {
        if (funct(influence.first, influence.second.fBoostTime, influence.second.fBoostValue))
            break;
    }
}

bool CActorCondition::ApplyBooster_script(const SBooster& B, LPCSTR sect)
{
    if (u32(B.m_type) >= eBoostMaxCount)
    {
        GEnv.ScriptEngine->script_log(
            LuaMessageType::Error, "CActorCondition : ApplyBooster : there is no booster of type %u", u32(B.m_type));
        return false;
    }
    return ApplyBooster(B, sect);
}

void CActorCondition::ClearAllBoosters()
{
    m_needs.medicines.clear();
    while (!m_needs.named.empty())
        StopNamed(shared_str(m_needs.named.back().name));
}

void CActorCondition::UpdateTutorialThresholds()
{
    string256 cb_name;
    static float _cPowerThr = pSettings->r_float("tutorial_conditions_thresholds", "power");
    static float _cPowerMaxThr = pSettings->r_float("tutorial_conditions_thresholds", "max_power");
    static float _cBleeding = pSettings->r_float("tutorial_conditions_thresholds", "bleeding");
    static float _cSatiety = pSettings->r_float("tutorial_conditions_thresholds", "satiety");
    static float _cRadiation = pSettings->r_float("tutorial_conditions_thresholds", "radiation");
    static float _cWpnCondition = pSettings->r_float("tutorial_conditions_thresholds", "weapon_jammed");
    static float _cPsyHealthThr = pSettings->r_float("tutorial_conditions_thresholds", "psy_health");

    bool b = true;
    if (b && !m_condition_flags.test(eCriticalPowerReached) && GetPower() < _cPowerThr)
    {
        m_condition_flags.set(eCriticalPowerReached, TRUE);
        b = false;
        xr_strcpy(cb_name, "_G.on_actor_critical_power");
    }

    if (b && !m_condition_flags.test(eCriticalMaxPowerReached) && GetMaxPower() < _cPowerMaxThr)
    {
        m_condition_flags.set(eCriticalMaxPowerReached, TRUE);
        b = false;
        xr_strcpy(cb_name, "_G.on_actor_critical_max_power");
    }

    if (b && !m_condition_flags.test(eCriticalBleedingSpeed) && BleedingSpeed() > _cBleeding)
    {
        m_condition_flags.set(eCriticalBleedingSpeed, TRUE);
        b = false;
        xr_strcpy(cb_name, "_G.on_actor_bleeding");
    }

    if (b && !m_condition_flags.test(eCriticalSatietyReached) && GetSatiety() < _cSatiety)
    {
        m_condition_flags.set(eCriticalSatietyReached, TRUE);
        b = false;
        xr_strcpy(cb_name, "_G.on_actor_satiety");
    }

    if (b && !m_condition_flags.test(eCriticalRadiationReached) && GetRadiation() > _cRadiation)
    {
        m_condition_flags.set(eCriticalRadiationReached, TRUE);
        b = false;
        xr_strcpy(cb_name, "_G.on_actor_radiation");
    }

    if (b && !m_condition_flags.test(ePhyHealthMinReached) && GetPsyHealth() < _cPsyHealthThr)
    {
        m_condition_flags.set(ePhyHealthMinReached, TRUE);
        b = false;
        xr_strcpy(cb_name, "_G.on_actor_psy");
    }

    if (b && !m_condition_flags.test(eCantWalkWeightReached) && IsCantWalkWeight())
    {
        m_condition_flags.set(eCantWalkWeightReached, TRUE);
        b = false;
        xr_strcpy(cb_name, "_G.on_actor_cant_walk_weight");
    }

    if (b && !m_condition_flags.test(eWeaponJammedReached) && m_object->inventory().GetActiveSlot() != NO_ACTIVE_SLOT)
    {
        PIItem item = m_object->inventory().ItemFromSlot(m_object->inventory().GetActiveSlot());
        CWeapon* pWeapon = smart_cast<CWeapon*>(item);
        if (pWeapon && pWeapon->GetCondition() < _cWpnCondition)
        {
            m_condition_flags.set(eWeaponJammedReached, TRUE);
            b = false;
            xr_strcpy(cb_name, "_G.on_actor_weapon_jammed");
        }
    }

    if (!b)
        call_named_function(cb_name, "the condition of the player");
}

bool CActorCondition::DisableSprint(SHit* pHDS)
{
    return (pHDS->hit_type != ALife::eHitTypeTelepatic) && (pHDS->hit_type != ALife::eHitTypeChemicalBurn) &&
        (pHDS->hit_type != ALife::eHitTypeBurn) && (pHDS->hit_type != ALife::eHitTypeLightBurn) &&
        (pHDS->hit_type != ALife::eHitTypeRadiation);
}

bool CActorCondition::PlayHitSound(SHit* pHDS)
{
    switch (pHDS->hit_type)
    {
    case ALife::eHitTypeTelepatic:
    case ALife::eHitTypeRadiation: return false;
    case ALife::eHitTypeShock:
    case ALife::eHitTypeBurn:
    case ALife::eHitTypeLightBurn:
    case ALife::eHitTypeChemicalBurn: return pHDS->damage() > g_player_condition->burn_heard;
    case ALife::eHitTypeStrike:
    case ALife::eHitTypeWound:
    case ALife::eHitTypeExplosion:
    case ALife::eHitTypeFireWound:
    case ALife::eHitTypeWound_2: return pHDS->damage() > g_player_condition->blow_heard;
    default: return true;
    }
}

float CActorCondition::HitSlowmo(SHit* pHDS)
{
    float ret;
    if (pHDS->hit_type == ALife::eHitTypeWound || pHDS->hit_type == ALife::eHitTypeStrike)
    {
        ret = pHDS->damage();
        clamp(ret, 0.0f, 1.f);
    }
    else
        ret = 0.0f;

    return ret;
}

void CActorCondition::PlayUseSound(const shared_str& sect)
{
    if (m_object != Level().CurrentViewEntity() || !pSettings->line_exist(sect, "use_sound"))
        return;
    if (m_use_sound._feedback())
        m_use_sound.stop();
    m_use_sound.create(pSettings->r_string(sect, "use_sound"), st_Effect, sg_SourceType);
    m_use_sound.play(nullptr, sm_2D | sm_IgnoreTimeFactor);
}

bool CActorCondition::ApplyInfluence(const SMedicineInfluenceValues& V, const shared_str& sect)
{
    PlayUseSound(sect);
    if (V.fTimeTotal > 0.0f)
        vitals::take_slowly(m_needs, V);
    else
        vitals::take(m_body, m_needs, V, 1.f, m_nature.least_wound, CanBeHarmed());
    return true;
}

bool CActorCondition::ApplyBooster(const SBooster& B, const shared_str& sect)
{
    if (B.fBoostValue <= 0.0f)
        return true;
    PlayUseSound(sect);

    // One of a kind at a time.
    SBooster& taken = m_needs.medicines[B.m_type] = B;
    taken.fBoostWhole = B.fBoostTime;
    return true;
}

void disable_input();
void enable_input();
void hide_indicators();
void show_indicators();

CActorDeathEffector::CActorDeathEffector(CActorCondition* parent, LPCSTR sect) // -((
    : m_pParent(parent)
{
    m_hands.take({.owner = hands::Owner::Faint});
    hide_indicators();

    AddEffector(Actor()->Cameras(), effActorDeath, sect);
    disable_input();
    LPCSTR snd = pSettings->r_string(sect, "snd");
    m_death_sound.create(snd, st_Effect, 0);
    m_death_sound.play_at_pos(nullptr, Fvector().set(0, 0, 0), sm_2D);

    SBaseEffector* pe = Actor()->Cameras().GetPPEffector((EEffectorPPType)effActorDeath);
    pe->m_on_b_remove_callback = MakeDelegate<&CActorDeathEffector::OnPPEffectorReleased>(this);
    m_b_actual = true;
    m_start_health = m_pParent->health();
}

CActorDeathEffector::~CActorDeathEffector() {}
void CActorDeathEffector::UpdateCL() { m_pParent->SetHealth(m_start_health); }
void CActorDeathEffector::OnPPEffectorReleased()
{
    m_b_actual = false;
    m_pParent->SetHealth(-1.0f);
}

void CActorDeathEffector::Stop()
{
    RemoveEffector(Actor()->Cameras(), effActorDeath);
    m_death_sound.destroy();
    enable_input();
    show_indicators();
    m_hands.give_back();
}
