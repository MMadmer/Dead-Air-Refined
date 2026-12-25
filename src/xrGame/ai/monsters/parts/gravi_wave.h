// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A wave the creature sends at its enemy: it goes to where he stood, throws about what lies on its way, and strikes him
// when it meets him. The mind sends it (burer/burer_state_attack_gravi.h), or a script has it sent.
#pragma once

#include "ai/monsters/creature_part.h"
#include "xrEngine/ObjectRef.h"
#include "xrEngine/Feel_Touch.h"

class CEntityAlive;

class GraviWave final : public CreaturePart
{
public:
    struct Numbers
    {
        float speed; // m/s
        float step; // m, how often it is looked at
        float radius; // m, of what it throws about
        float impulse_to_objects; // for each kilogram
        float impulse_to_enemy;
        float power;
        float nearest; // m to the enemy
        float farthest;
        u32 rest; // ms, between two waves
        u32 hold; // ms, at the longest before it is sent
    };

private:
    Numbers m_numbers{};
    pcstr m_particles{};
    pcstr m_particles_prepare{};
    ref_sound m_sound;

    // There is a wave as long as there is whom it goes to.
    ObjectRef<const CEntityAlive> m_enemy;
    Fvector m_from{};
    Fvector m_at{};
    Fvector m_to{};
    u32 m_moved{};
    xr_vector<IGameObject*> m_nearest;

    bool m_ordered{};
    bool m_in_three{};

public:
    using CreaturePart::CreaturePart;

    void load(pcstr section) override;
    void reload() override;
    void update_frame() override;

    [[nodiscard]] const Numbers& numbers() const { return m_numbers; }
    // The model has a motion for each of the three: getting ready, holding, sending.
    [[nodiscard]] bool in_three() const { return m_in_three; }

    [[nodiscard]] bool ordered() const { return m_ordered; }
    void order(bool wave) { m_ordered = wave; }

    void prepare();
    void stop_preparing();
    void send();

private:
    bool strikes(const CEntityAlive& enemy, const Fvector& at, const Fvector& to_enemy);
    void show(const Fvector& direction);
    void throw_about();
};
