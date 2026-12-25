#pragma once

class CWound;
namespace combat { struct Harm; }
namespace combat { struct Load; }

class NET_Packet;
class CEntityAlive;
class CLevel;

#include "object/condition/Vitals.h"
#include "xrEngine/ObjectRef.h"
#include "base/hit_immunity.h"

struct SHit;

// tamlin: XXX: Place this array in a C++ source file, not the header.
// Xottab_DUTY: Array currently used in eatable_item.cpp and UIBoosterInfo.cpp
static const pcstr ef_boosters_section_names[] =
{
    "boost_health_restore",
    "boost_power_restore",
    "boost_radiation_restore",
    "boost_bleeding_restore",
    "boost_max_weight",
    "boost_radiation_protection",
    "boost_telepat_protection",
    "boost_chemburn_protection",
    "boost_burn_immunity",
    "boost_shock_immunity",
    "boost_radiation_immunity",
    "boost_telepat_immunity",
    "boost_chemburn_immunity",
    "boost_explosion_immunity",
    "boost_strike_immunity",
    "boost_fire_wound_immunity",
    "boost_wound_immunity"
};

class CEntityConditionSimple
{
protected:
    vitals::State m_body;

public:
    virtual ~CEntityConditionSimple() = default;

    IC float GetHealth() const { return m_body.health; }
    IC void SetHealth(const float value) { m_body.health = value; }
    IC float GetMaxHealth() const { return m_body.health_max; }
    IC const float& health() const { return m_body.health; }
    IC float& max_health() { return m_body.health_max; }
};

class CEntityCondition : public CEntityConditionSimple, public CHitImmunity
{
private:
    bool m_use_limping_state{};
    CEntityAlive* m_object;

public:
    CEntityCondition(CEntityAlive* object);

    virtual void LoadCondition(LPCSTR section);
    virtual void LoadTwoHitsDeathParams(LPCSTR section);

    virtual void save(NET_Packet& output_packet);
    virtual void load(IReader& input_packet);

    IC float GetPower() const { return m_body.power; }
    IC void SetPower(float value) { m_body.power = clampr(value, 0.f, m_body.power_max); }
    IC float GetRadiation() const { return m_body.radiation; }
    IC void SetRadiation(float value) { m_body.radiation = value; }
    IC float GetPsyHealth() const { return m_body.psy_health; }
    IC float GetSatiety() const { return 1.0f; }
    IC float GetEntityMorale() const { return m_body.morale; }
    IC float GetHealthLost() const { return m_fHealthLost; }
    // the health change hits have queued for the next update
    IC float PendingHealthDelta() const { return m_body.pending.health; }
    virtual bool IsLimping() const;

    virtual void ChangeSatiety(const float value){};
    void ChangeHealth(const float value);
    void ChangePower(const float value);
    void ChangeRadiation(const float value);
    void ChangePsyHealth(const float value);
    virtual void ChangeAlcohol(const float value){};

    IC void SetMaxPower(const float val) { m_body.power_max = clampr(val, 0.1f, 1.0f); }
    IC float GetMaxPower() const { return m_body.power_max; }
    void ChangeBleeding(const float percent);

    // Nobody is circumspect: the name stays for the scripts.
    void ChangeCircumspection(const float /*value*/) {}
    void ChangeEntityMorale(const float value);

    virtual CWound* ConditionHit(SHit* pHDS);
    //обновления состояния с течением времени
    virtual void UpdateCondition();
    void UpdateWounds();
    void UpdateConditionTime();
    IC void SetConditionDeltaTime(float DeltaTime) { m_fDeltaTime = DeltaTime; };
    //скорость потери крови из всех открытых ран
    float BleedingSpeed() const { return m_body.bleeding(); }

    // The entity itself once whoever hit it is gone.
    IGameObject* GetWhoHitLastTime();
    u16 GetWhoHitLastTimeID();
    // The wound of the bone that was hit, until the wounds change next.
    CWound* AddWound(float hit_power, ALife::EHitType hit_type, u16 element);

    IC void SetCanBeHarmedState(bool CanBeHarmed) { m_bCanBeHarmed = CanBeHarmed; }
    IC bool CanBeHarmed() const { return m_bCanBeHarmed; };
    virtual bool ApplyInfluence(const SMedicineInfluenceValues& V, const shared_str& sect);
    virtual bool ApplyBooster(const SBooster& B, const shared_str& sect);
    void ClearWounds();

protected:
    // What a step of the body is told of the world.
    vitals::Around around() const;

    //изменение силы хита в зависимости от надетого костюма
    //(только для InventoryOwner)
    void HitOutfitEffect(combat::Load& load, bool wears);
    combat::Harm HarmOf(const combat::Load& load) const;
    //изменение потери сил в зависимости от надетого костюма
    float HitPowerEffect(float power_loss);

    vitals::Nature m_nature;

    //части хита, затрачиваемые на уменьшение здоровья и силы
    float m_fHealthHitPart{1.f};
    float m_fPowerHitPart{0.5f};

    //потеря здоровья от последнего хита
    float m_fHealthLost{};

    //для отслеживания времени
    u64 m_iLastTimeCalled{};
    float m_fDeltaTime{};
    //кто нанес последний хит
    ObjectRef<IGameObject> m_pWho;

    //для передачи параметров из DamageManager
    float m_fHitBoneScale{1.f};
    float m_fWoundBoneScale{1.f};

    float m_limping_threshold{0.5f};

    bool m_bTimeValid{};
    bool m_bCanBeHarmed{true};

public:
    virtual void reinit();

    IC const float fdelta_time() const { return (m_fDeltaTime); }
    IC xr_vector<CWound>& wounds() { return m_body.wounds; }
    // None: the bone has no wound.
    CWound* WoundOf(u16 bone);
    IC float& hit_bone_scale() { return (m_fHitBoneScale); }
    IC float& wound_bone_scale() { return (m_fWoundBoneScale); }
    IC const vitals::Rates& rates() const { return m_body.rates; }
};
