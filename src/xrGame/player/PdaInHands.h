// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The PDA in the player's hands. Its window leads (da_pda3d.h): while it is open on the device the player holds the device
// up, and closing it puts the device away. The device is no item of the inventory: it asks for both hands
// (hands::Owner::Pda), waits until they are empty, and gives them back when it is put away, whatever happens meanwhile to
// what lies in the slots. Whoever is stronger takes the hands at once, and the device comes up again after him.
//
// Fire, held, raises it to the face and leaves the view to the player; aim raises it with the cursor on the screen.
#pragma once

#include "object/HudSound.h"
#include "item/InHands.h"
#include "base/combat/StateTimeline.h"
#include "item/HandsHold.h"
#include "xrEngine/xr_level_controller.h"

#include <initializer_list>
#include <optional>
#include "base/actor_defs.h"
#include "object/IPlayer.h"
#include "item/HandsDirector.h"

class CActor;

class WeaponDef;

class PdaInHands final : public InHands, private hands::Guest
{
public:
    enum class Stage : u8
    {
        Away,
        Waits, // for the hands
        Rises,
        Held,
        Goes,
    };

    explicit PdaInHands(CActor& holder) : m_holder(holder) {}

    // Once a frame, when the hands are settled and before the camera.
    void Update();
    // The holder leaves the level.
    void Forget();

    // The key is the device's.
    bool Press(EGameActions action);
    bool Release(EGameActions action);
    // The player does something: he is not bored.
    void Stir();

    [[nodiscard]] Stage stage() const { return m_stage; }
    [[nodiscard]] bool IsShown() const { return m_stage >= Stage::Rises; }
    [[nodiscard]] bool IsRaised() const { return m_raised; }
    // Of the hands, as a weapon answers it.
    [[nodiscard]] float HudFov() const;
    // How much nearer the world is with the device at the face.
    [[nodiscard]] float Zoom() const;

    const shared_str& HudSection() const override { return m_hud_section; }
    IPlayer* HoldingActor() const override;
    void RestHands(bool cut_clip) override;
    void OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd) override;
    u8 GetCurrentHudOffsetIdx() override { return m_raised || m_share > 0.f ? 1 : 0; }
    void UpdateHudAdditonal(Fmatrix& hands) override;
    float GetHudAimFactor() const override { return m_share; }
    float GetInertionFactor() override { return 1.f - m_share; }

private:
    struct Headgear
    {
        bool lamp{};
        bool headlamp{};
        bool night_vision{};
        bool operator==(const Headgear&) const = default;
    };

    void hands_given() override { m_given = true; }
    void hands_taken() override;

    void Ask();
    [[nodiscard]] bool AreHandsEmpty() const;
    void Rise();
    void Hold();
    void PutDown();
    // Out of the hands at once, and out of them for good.
    void Drop();
    void GiveBack();

    void Raise(bool with_cursor);
    void Lower();
    void Rest(bool keep_cycle);
    void AnswerHeadgear();

    // The length of what plays, in milliseconds; 0 when it is a cycle or there is no such motion.
    u32 Play(pcstr motion);
    void PlayStage(pcstr motion);
    bool PlayFirstOf(std::initializer_list<pcstr> clips);
    [[nodiscard]] bool HasMotion(pcstr motion) const;
    void Sound(pcstr alias);

    CActor& m_holder;
    HandsHold m_hands;
    HUD_SOUND_COLLECTION m_sounds;
    shared_str m_hud_section;
    const WeaponDef* m_def{}; // the section of the device says in a weapon's words how it is raised to the face
    combat::StateTimeline m_clip; // the motion with an end that is on
    shared_str m_cycle; // or the one without
    std::optional<Headgear> m_headgear; // as it was last seen
    float m_share{}; // how far the device is at the face
    u32 m_stirred{};
    Stage m_stage{Stage::Away};
    bool m_given{};
    bool m_raised{};
    bool m_at_face{}; // the hands play the motions of the face
    bool m_wants_cursor{}; // as soon as it is up
};
