#pragma once

#include "base/artefact_def.h"
#include "base/artefact_overrides.h"
#include "item/hud_item_object.h"
#include "object/light_fixture.h"
#include "object/GameObject.h"
#include "base/hit_immunity.h"
#include "item/HudItem.h"

class ArtefactActivation;
class CSE_Abstract;

// An artefact is its section (artefact_def.h), the numbers scripts gave it in place of the section's
// (artefact_overrides.h) and its parts: what it does on the ground (parts/artefact_parts.h), how it keeps out of sight
// (parts/hiding_part.h).
class CArtefact : public CHudItemObject
{
    using inherited = CHudItemObject;

public:
    enum EAFHudStates
    {
        eActivating = eLastBaseState + 1,
    };

    CArtefact();
    virtual ~CArtefact();

    virtual void Load(LPCSTR section) override;
    virtual bool net_Spawn(CSE_Abstract* DC) override;
    virtual void net_Destroy() override;

    virtual void OnH_A_Chield() override;
    virtual void OnH_B_Independent(bool just_before_destroy) override;
    virtual void OnActiveItem() override;
    virtual void OnHiddenItem() override;

    virtual void UpdateCL() override;
    virtual void shedule_Update(u32 dt) override;

    virtual bool CanTake() const override;

    virtual bool renderable_ShadowGenerate() override { return false; }
    virtual bool renderable_ShadowReceive() override { return true; }
    virtual void create_physic_shell() override;

    virtual CArtefact* cast_artefact() override { return this; }

    // A second of wearing it.
    float GetHealthPower() const { return m_powers.health; }
    float GetRadiationPower() const { return m_powers.radiation; }
    float GetSatietyPower() const { return m_powers.satiety; }
    float GetPowerPower() const { return m_powers.power; }
    float GetBleedingPower() const { return m_powers.bleeding; }
    float AdditionalInventoryWeight() const { return m_carry_weight; }
    float ArtefactHitImmunity(ALife::EHitType hitType) const { return m_immunities.GetHitImmunity(hitType); }

    // Each of these stays with the artefact in the saves.
    void SetRuntimeWeight(float value) { SetValue(ArtefactValue::Weight, value); }
    void SetHealthPower(float value) { SetValue(ArtefactValue::Health, value); }
    void SetRadiationPower(float value) { SetValue(ArtefactValue::Radiation, value); }
    void SetSatietyPower(float value) { SetValue(ArtefactValue::Satiety, value); }
    void SetPowerPower(float value) { SetValue(ArtefactValue::Power, value); }
    void SetBleedingPower(float value) { SetValue(ArtefactValue::Bleeding, value); }
    void SetAdditionalInventoryWeight(float value) { SetValue(ArtefactValue::CarryWeight, value); }
    void SetArtefactHitImmunity(ALife::EHitType hitType, float value);

    // What it was born with in place of the number of its section: its entity has it, and one of the above is above it.
    void SetBirthValue(ArtefactValue place, float value);

    // The chunk AFO1 of the extension save: the overrides of every artefact of the world, by their ids.
    [[nodiscard]] static xr_vector<SArtefactOverrideSaveState> CollectOverrideSaveState();
    static void StageOverrideSaveState(const xr_vector<SArtefactOverrideSaveState>& state);
    static void ClearOverrideSaveState();
    static void ForgetOverrideSaveState(const CSE_Abstract& serverObject);

    u8 GetAfRank() const { return m_artefact_def->rank; }
    bool Works(bool has_battery) const { return m_artefact_def->works(has_battery); }

    // Off its owner and, stage by stage, into the anomaly its section names.
    void ActivateArtefact();
    bool IsActivated() const { return !!m_activation; }

    void SwitchVisibility(bool seen);
    void FollowByPath(LPCSTR path_name, int start_idx, Fvector magic_force);

    // Its light and its particles.
    void SetAura(bool on);

    void MoveTo(const Fvector& position) override;
    void ForceTransform(const Fmatrix& m) override;

    virtual void PlayAnimIdle() override;
    virtual void Hide();
    virtual void Show();
    virtual void UpdateXForm() override;
    virtual bool Action(u16 cmd, u32 flags) override;
    virtual void OnStateSwitch(u32 S, u32 oldState) override;
    virtual void OnAnimationEnd(u32 state) override;

protected:
    // A restless one lies still while it is far from the eye, and once it is on its way to an anomaly.
    void UpdateParts() override;

private:
    float Value(ArtefactValue place) const;
    void Take(ArtefactValue place, float value);
    void SetValue(ArtefactValue place, float value);
    SArtefactOverrideSaveState Overrides() const;

    const ArtefactDef* m_artefact_def{};
    ArtefactPowers m_powers;
    CHitImmunity m_immunities;
    float m_carry_weight{};
    u32 m_overridden{}; // a bit for an ArtefactValue

    LightFixture m_light;
    xr_unique_ptr<ArtefactActivation> m_activation;
    bool m_lively{true};

    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};
