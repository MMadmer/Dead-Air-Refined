#pragma once

#include "item/inventory_item_object.h"
#include "object/HudSound.h"
#include "object/light_fixture.h"
#include "xrEngine/ObjectRef.h"
#include "object/GameObject.h"
#include "object/IPlayer.h"

class CEffectorPP;
class CEntityAlive;

class CActor;
class CSE_Abstract;
struct SInvItemPlace;

class CLAItem;
class CNightVisionEffector;

class CTorch : public CInventoryItemObject
{
private:
    using inherited = CInventoryItemObject;

protected:
    float fBrightness;
    const CLAItem* lanim;

    u16 guid_bone;
    shared_str light_trace_bone;

    float m_delta_h;

    // The beam of the actor's torch against his look, in radians of heading and pitch (UpdateBeam).
    struct BeamMotion
    {
        Fvector2 look{};     // the look it followed last
        Fvector2 offset{};   // of the beam from the look, sprung
        Fvector2 velocity{}; // of the offset
        u32 frame{u32(-1)};  // it was moved in last
        float run{};         // the share of the running sway
        float breath{};      // the breathing's phase
        bool landing{};
    } m_beam;

    // Each lamp has a switch of its own. Scripts dress the first as what is held in the hand, the second is the headlamp.
    bool m_lamp_on{};
    bool m_headlamp_on{};
    bool m_headlamp_dark{}; // for a moment of a failing battery: it stays switched on
    bool m_headlamp_last{}; // it was switched after the first lamp
    LightFixture m_light;
    LightFixture m_second_light;
    LightFixture m_glow;

    // Where the lights stand, worked out for the three of them once an update of the torch: a torch that is not updated
    // stands still.
    struct Aim
    {
        Fmatrix lamp{Fidentity};
        Fmatrix beam{Fidentity}; // the axes alone
        bool of_actor{};
    } m_aim;
    bool m_aim_is_due{};
    Fvector m_torch_offset;
    Fcolor m_torch_color;
    Fcolor m_torch2_color;
    float m_torch_inertion;

private:
    inline bool can_use_dynamic_lights();
    void ShowLamps();
    void ApplyColor();
    void ApplySecondColor();
    // The lights take their place anew when they are next placed.
    void AimAnew();
    const Aim& TakeAim();
    // At so much from the lamp along its own axes.
    Fmatrix PlaceAt(const Fvector& offset);
    Fmatrix LightPlace();
    Fmatrix SecondLightPlace();
    Fmatrix GlowPlace();
    // The heading and pitch of the beam for the actor's look this frame.
    Fvector2 UpdateBeam(CActor& actor, const Fvector2& look);

public:
    CTorch();
    ~CTorch() override;

    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void net_Export(NET_Packet& P) override; // export to server

    void OnH_A_Chield() override;
    void OnH_B_Independent(bool just_before_destroy) override;
    void OnMoveToRuck(const SInvItemPlace& prev) override;

    void UpdateCL() override;

    void Switch();
    void Switch(bool light_on);
    void Switch2(bool light_on);
    void SetHeadlampDark(bool dark);
    void TurnOff();

    bool LampOn() const { return m_lamp_on; }
    bool HeadlampOn() const { return m_headlamp_on; }
    bool IsOn() const { return m_lamp_on || m_headlamp_on; }
    // A beam of it can be seen; scripts keep the first lamp switched on without a range and a colour.
    bool Shines() const;
    // The answer of torch_enabled() to scripts: the lamp that was switched last.
    bool torch_active() const { return m_headlamp_last ? m_headlamp_on : m_lamp_on; }

    void SetTorchSpot(bool spot);
    void SetTorchRadius(float value);
    void SetTorchRange(float value);
    void SetTorchInertion(float value);
    void SetTorchColorR(float value);
    void SetTorchColorG(float value);
    void SetTorchColorB(float value);
    void SetTorchColorA(float value);
    void SetTorchOffsetX(float value);
    void SetTorchOffsetY(float value);
    void SetTorchOffsetZ(float value);
    void SetTorchAnimation(LPCSTR value);
    void SetTorchTexture(LPCSTR value);

    void SetTorch2Radius(float value);
    void SetTorch2Range(float value);
    void SetTorch2ColorR(float value);
    void SetTorch2ColorG(float value);
    void SetTorch2ColorB(float value);
    void SetTorch2ColorA(float value);
    void SetTorch2OffsetX(float value);
    void SetTorch2OffsetY(float value);
    void SetTorch2OffsetZ(float value);

    bool can_be_attached() const override;

    // CAttachableItem
    void enable(bool value) override;

public:
    void SwitchNightVision();
    void SwitchNightVision(bool light_on, bool use_sounds = true);

    bool NightVisionEnabled() const { return m_bNightVisionEnabled; }
    // The effect of a device that brings a vision of its own; it does so from the slot of night vision devices.
    const shared_str& NightVisionSection() const { return m_NightVisionSect; }
    bool GetNightVisionStatus() const { return m_bNightVisionOn && !m_vision_covered; }
    // A sight with a vision of its own takes the place of the one that is switched on, and the device reads as off until it
    // is switched again or that sight has gone.
    void CoverNightVision(u16 sight);
    void UncoverNightVision(u16 sight);
    bool HidesNightVision(u16 sight) const { return m_bNightVisionOn && m_covering_sight == sight; }
    CNightVisionEffector* GetNightVision() { return m_night_vision; }
protected:
    shared_str m_NightVisionSect;
    bool m_bNightVisionEnabled;
    bool m_bNightVisionOn; // as its wearer wants it
    bool m_vision_covered{};
    u16 m_covering_sight{u16(-1)};

    CNightVisionEffector* m_night_vision;
    HUD_SOUND_COLLECTION m_sounds;

    enum EStats
    {
        eTorchActive = (1 << 0),
        eNightVisionActive = (1 << 1),
        eAttached = (1 << 2)
    };

public:
    bool use_parent_ai_locations() const override { return (!H_Parent()); }
    void create_physic_shell() override;
    void activate_physic_shell() override;
    void setup_physic_shell() override;

    void afterDetach() override;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CGameObject);
};

class CNightVisionEffector
{
    ObjectRef<CEntityAlive> m_wearer;
    HUD_SOUND_COLLECTION m_sounds;

    [[nodiscard]] CEffectorPP* Shown() const;

public:
    enum EPlaySounds
    {
        eStartSound = 0,
        eStopSound,
        eIdleSound,
        eBrokeSound
    };
    CNightVisionEffector(const shared_str& sect);
    void Start(const shared_str& sect, IPlayer* wearer, bool play_sound = true);
    void Stop(const float factor, bool play_sound = true);
    bool IsActive();
    void OnDisabled(IPlayer* wearer, bool play_sound = true);
    void PlaySounds(EPlaySounds which);
};
