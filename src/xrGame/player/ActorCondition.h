// ActorCondition.h: класс состояния игрока
//

#pragma once

#include "object/EntityCondition.h"
#include "item/HandsHold.h"
#include "object/condition/Vitals.h"
#include "base/alife_space.h"

class CWound;
struct SHit;

class CActor;
class CActorDeathEffector;

class CActorCondition : public CEntityCondition
{
private:
    using inherited = CEntityCondition;
    enum
    {
        eCriticalPowerReached = (1 << 0),
        eCriticalMaxPowerReached = (1 << 1),
        eCriticalBleedingSpeed = (1 << 2),
        eCriticalSatietyReached = (1 << 3),
        eCriticalRadiationReached = (1 << 4),
        eWeaponJammedReached = (1 << 5),
        ePhyHealthMinReached = (1 << 6),
        eCantWalkWeight = (1 << 7), // in a save alone: IsCantWalkWeight answers it
        eCantWalkWeightReached = (1 << 8),
    };
    Flags16 m_condition_flags;

private:
    CActor* m_object;
    CActorDeathEffector* m_death_effector;
    void UpdateTutorialThresholds();
    // What the player is stepped with; worn: what he wears acts in the step (in a frame it is left to Wear).
    vitals::Around surroundings(bool worn);
    // Tells of the boosters of modules whose time is over.
    void TellEnded();
    // By a script, until it takes it back itself.
    void Boost(EBoostParams type, float value) { m_needs.by_scripts[type] += value; }
    void SoberUp();
    void ShowEffects();
    void PlayUseSound(const shared_str& sect);

    vitals::Needs m_needs;
    vitals::Hunger m_hunger;
    xr_vector<vitals::Worn> m_worn;
    // Game seconds for which what he wears has not acted yet.
    float m_worn_time{};

    // What fields and zones have done to him of late, faded over a couple of seconds: it goes on for as long as he stays.
    vitals::Exposure m_exposure;
    float m_exposure_at{};
    void DecayExposure();

    vitals::Forecast m_last_forecast;
    // The effect of a troubled mind that this level has.
    shared_str m_psy_effect;
    bool m_has_death_effect{};
    u32 m_hurts{};

public:
    CActorCondition(CActor* object);
    ~CActorCondition() override;

    void LoadCondition(LPCSTR section) override;
    void reinit() override;

    CWound* ConditionHit(SHit* pHDS) override;
    // The hits so far that took any health, however little, or were blows that the outfit stopped.
    u32 Hurts() const { return m_hurts; }
    // The health a hit of this power would take, through the outfit and the immunities, without
    // dealing it. The landing roll asks before it commits: a roll into a lethal drop is no roll.
    float PredictHealthLoss(float hit_power, ALife::EHitType hit_type, s16 element, float worn_share);
    void UpdateCondition() override;
    // Lets what he wears act for the time since it did last; false: that is too short yet.
    bool Wear();

    // What a long stretch of game time would do to the actor lying still - a sleep: the very steps the real one takes.
    // satiety_add, psy_add, radiation_add: what the scripts hand him at bedtime.
    vitals::Forecast ForecastTimeJump(float game_seconds, float satiety_add, float psy_add, float radiation_add);
    const vitals::Forecast& LastForecast() const { return m_last_forecast; }

    void ChangeAlcohol(const float value) override;
    void ChangeSatiety(const float value) override;

    void WoundForEach(const luabind::functor<bool>& funct);
    void BoosterForEach(const luabind::functor<bool>& funct);
    bool ApplyBooster_script(const SBooster& B, LPCSTR sect);
    void ClearAllBoosters();
    void BoostMaxWeight(const float value) { Boost(eBoostMaxWeight, value); }
    void BoostHpRestore(const float value) { Boost(eBoostHpRestore, value); }
    void BoostPowerRestore(const float value) { Boost(eBoostPowerRestore, value); }
    void BoostRadiationRestore(const float value) { Boost(eBoostRadiationRestore, value); }
    void BoostBleedingRestore(const float value) { Boost(eBoostBleedingRestore, value); }
    void BoostBurnImmunity(const float value) { Boost(eBoostBurnImmunity, value); }
    void BoostShockImmunity(const float value) { Boost(eBoostShockImmunity, value); }
    void BoostRadiationImmunity(const float value) { Boost(eBoostRadiationImmunity, value); }
    void BoostTelepaticImmunity(const float value) { Boost(eBoostTelepaticImmunity, value); }
    void BoostChemicalBurnImmunity(const float value) { Boost(eBoostChemicalBurnImmunity, value); }
    void BoostExplImmunity(const float value) { Boost(eBoostExplImmunity, value); }
    void BoostStrikeImmunity(const float value) { Boost(eBoostStrikeImmunity, value); }
    void BoostFireWoundImmunity(const float value) { Boost(eBoostFireWoundImmunity, value); }
    void BoostWoundImmunity(const float value) { Boost(eBoostWoundImmunity, value); }
    void BoostRadiationProtection(const float value) { Boost(eBoostRadiationProtection, value); }
    void BoostTelepaticProtection(const float value) { Boost(eBoostTelepaticProtection, value); }
    void BoostChemicalBurnProtection(const float value) { Boost(eBoostChemicalBurnProtection, value); }
    const vitals::Medicines& GetCurBoosterInfluences() const { return m_needs.medicines; }
    // The boosters of modules (player/named_boosters.h). One that works already goes on anew: false.
    const xr_vector<vitals::NamedMedicine>& NamedMedicines() const { return m_needs.named; }
    bool StartNamed(const vitals::NamedMedicine& medicine);
    bool StopNamed(const shared_str& name);
    // `own` with all that boosters and scripts give of this type now.
    float Boosted(EBoostParams type, float own = 0.f) const { return vitals::boosted(m_needs, type, own); }
    vitals::Rates rates() const { return vitals::boosted(m_needs, m_body.rates); }
    // хромание при потере сил и здоровья
    bool IsLimping() const override;
    virtual bool IsCantWalk() const;
    virtual bool IsCantWalkWeight() const;
    virtual bool IsCantSprint() const;

    void PowerHit(float power, bool apply_outfit);
    void ConditionJump(float weight);
    void ConditionWalk(float weight, bool sprint);
    void ConditionStand(float weight);
    float MaxWalkWeight() const { return Boosted(eBoostMaxWeight, m_max_walk_weight); }
    void SetMaxWalkWeight(float weight) { m_max_walk_weight = weight - Boosted(eBoostMaxWeight); }
    float GetAlcohol() { return m_needs.alcohol; }
    float GetPsy() { return 1.0f - GetPsyHealth(); }
    float GetSatiety() const { return m_needs.satiety; }
    float GetSatietyPower() const { return Boosted(eBoostPowerRestore, m_needs.satiety_power) * m_needs.satiety; }
    void AffectDamage_InjuriousMaterialAndMonstersInfluence();
    float GetInjuriousMaterialDamage();

    void SetZoneDanger(float danger, ALife::EInfluenceType type);
    float GetZoneDanger() const;

public:
    IC CActor& object() const
    {
        VERIFY(m_object);
        return (*m_object);
    }
    void save(NET_Packet& output_packet) override;
    void load(IReader& input_packet) override;
    const vitals::Hunger& hunger() const { return m_hunger; }
    float GetZoneMaxPower(ALife::EInfluenceType type) const;
    float GetZoneMaxPower(ALife::EHitType hit_type) const;

    bool DisableSprint(SHit* pHDS);
    bool PlayHitSound(SHit* pHDS);
    float HitSlowmo(SHit* pHDS);
    bool ApplyInfluence(const SMedicineInfluenceValues& V, const shared_str& sect) override;
    bool ApplyBooster(const SBooster& B, const shared_str& sect) override;
    float GetMaxPowerRestoreSpeed() const { return m_max_power_restore_speed; };
    float GetMaxWoundProtection() const { return m_max_wound_protection; };
    float GetMaxFireWoundProtection() const { return m_max_fire_wound_protection; };
protected:
    combat::Boosters BoostedAgainst(ALife::EHitType hit) const override { return vitals::boosted_against(m_needs, hit); }

    float m_fV_Alcohol;
    float m_fPowerLeakSpeed;

    float m_fJumpPower;
    float m_fStandPower;
    float m_fWalkPower;
    float m_fJumpWeightPower;
    float m_fWalkWeightPower;
    float m_fOverweightWalkK;
    float m_overweight_sprint_rate{};
    float m_overweight_sprint_power{};
    float m_fOverweightJumpK;
    float m_fSprintK;
    float m_max_walk_weight; // his own, without what boosters add

    float m_zone_max_power[ALife::infl_max_count];
    float m_zone_danger[ALife::infl_max_count];
    float m_f_time_affected;
    float m_max_power_restore_speed;
    float m_max_wound_protection;
    float m_max_fire_wound_protection;

    mutable bool m_bLimping{ false };
    mutable bool m_bCantWalk{ false };
    mutable bool m_bCantSprint{ false };

    //порог силы и здоровья меньше которого актер начинает хромать
    float m_fLimpingPowerBegin;
    float m_fLimpingPowerEnd;
    float m_fCantWalkPowerBegin;
    float m_fCantWalkPowerEnd;

    float m_fCantSprintPowerBegin;
    float m_fCantSprintPowerEnd;

    float m_fLimpingHealthBegin;
    float m_fLimpingHealthEnd;

    ref_sound m_use_sound;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

class CActorDeathEffector
{
    CActorCondition* m_pParent;
    ref_sound m_death_sound;
    bool m_b_actual;
    float m_start_health;
    HandsHold m_hands; // a dying man draws nothing
    void OnPPEffectorReleased();

public:
    CActorDeathEffector(CActorCondition* parent, LPCSTR sect); // -((
    ~CActorDeathEffector();
    void UpdateCL();
    IC bool IsActual() { return m_b_actual; }
    void Stop();
};
