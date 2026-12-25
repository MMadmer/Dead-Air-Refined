#pragma once
#include "item/detect_list.h"
#include "base/detector_def.h"
#include "item/hud_item_object.h"
#include "object/light_fixture.h"
#include "item/Artefact.h"
#include "object/GameObject.h"
#include "item/HudItem.h"

class CParticlesObject;
class CSE_Abstract;
struct SInvItemPlace;

class CUIArtefactDetectorBase;

// An instrument for the left hand: a detector of artefacts, or a lamp or a glowstick held like one. It works while it is in
// the hands of the one the player looks through.
class CCustomDetector : public CHudItemObject
{
    using inherited = CHudItemObject;

public:
    enum EDetectorStates
    {
        eIdleZoom = eLastBaseState + 1,
    };

    // It finds artefacts of this rank and below.
    explicit CCustomDetector(u8 rank);
    ~CCustomDetector() override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void Load(LPCSTR section) override;

    void OnH_A_Chield() override;
    void OnH_B_Independent(bool just_before_destroy) override;

    void shedule_Update(u32 dt) override;
    void UpdateCL() override;

    bool IsWorking();

    void OnMoveToRuck(const SInvItemPlace& prev) override;

    // Taking it into the hands and putting it away is what a detector does by itself, whatever is active.
    void OnActiveItem() override {}
    void OnHiddenItem() override {}
    void OnStateSwitch(u32 S, u32 oldState) override;
    void OnAnimationEnd(u32 state) override;
    void UpdateXForm() override;

    void ToggleDetector(bool bFastMode);
    void HideDetector(bool bFastMode);
    void ShowDetector(bool bFastMode);
    bool CheckCompatibility(CHudItem* itm) override;

    float Reach() const { return m_detector_def->reach; }

    u32 ef_detector_type() const override { return 1; };

protected:
    struct NearestArtefact
    {
        const CArtefact* artefact{}; // or none in reach
        float share{}; // of the reach: how far it is
        bool signalled{}; // it was heard just now
    };

    // Calls `visit(found, distance)` for every artefact in reach that nobody holds. One that keeps out of sight comes out
    // when the detector is near enough.
    template <typename Visit>
    void EachArtefact(Visit&& visit)
    {
        for (ArtefactsInReach::Found& found : m_artefacts)
        {
            if (found.thing->H_Parent())
                continue;
            const float distance = Position().distance_to(found.thing->Position());
            if (distance < m_detector_def->reveal_reach)
                found.thing->SwitchVisibility(true);
            visit(found, distance);
        }
    }

    // Sounds for the nearest artefact when its time comes.
    NearestArtefact ListenForArtefacts();

    // What it shows of the artefacts, every frame it works.
    virtual void UpdateAf() {}
    virtual void CreateUI() {}

    const DetectorDef* m_detector_def{};
    xr_unique_ptr<CUIArtefactDetectorBase> m_ui;

private:
    bool CheckCompatibilityInt(CHudItem* itm, u16* slot_to_activate);
    void TurnDetectorInternal(bool b);
    void UpdateVisibility();
    void LeaveHand(bool at_once);

    void SwitchLampOn();
    Fmatrix LampPlace();
    bool TorchShinesInstead();

    void StartWorldParticles();
    void ShowHudParticles(bool on);
    void MoveHudParticles();

    ArtefactsInReach m_artefacts;
    bool m_bWorking{};
    bool m_bFastAnimMode{};
    bool m_bNeedActivation{};

    LightFixture m_light;
    u16 m_light_bone{u16(-1)};
    u16 m_particles_bone{u16(-1)};
    CParticlesObject* m_hud_particles{};
};
