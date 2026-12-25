// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#include "object/parts/object_parts.h"
#include "xrEngine/ObjectRef.h"

class CGameObject;
struct SHit;

class CEntityAlive;
class CParticlesObject;
struct SPHContactEvent;

// What a restless thing does while it lies on the ground.
namespace Parts
{
// Rolls about: now and then a small push along the ground.
class Rolling final : public ObjectPart
{
    u32 m_period{1000};
    float m_impulse_min{45.f};
    float m_impulse_max{90.f};
    u32 m_last{};

public:
    static constexpr pcstr part_name = "rolling";

    explicit Rolling(CGameObject& object) : ObjectPart(object) {}

    void load(pcstr section) override;
    void frame() override;
};

// Is pushed up whenever something is closer under it than `jump_height`: hangs and hops there.
class Levitation final : public ObjectPart
{
    float m_height{};

public:
    static constexpr pcstr part_name = "levitation";

    explicit Levitation(CGameObject& object) : ObjectPart(object) {}

    void load(pcstr section) override;
    void frame() override;
};

// Takes the push out of a hit stronger than `impulse_threshold` and answers with an effect. Glows where it appeared
// until somebody takes it.
class Discharge final : public ObjectPart
{
    float m_threshold{10.f};
    shared_str m_effect;
    shared_str m_glow_name;
    CParticlesObject* m_glow{};
    u32 m_last_frame{};

public:
    static constexpr pcstr part_name = "discharge";

    explicit Discharge(CGameObject& object) : ObjectPart(object) {}
    ~Discharge() override;

    void load(pcstr section) override;
    void spawned() override;
    void leaving() override;
    void frame() override;
    void hit(SHit& hit) override;
};

// A hit stronger than `impulse_threshold` with somebody alive around charges it: it leaps at one after another until
// the energy is spent, and nobody picks it up meanwhile.
class Leaping final : public ObjectPart
{
    float m_threshold{10.f};
    float m_radius{10.f};
    float m_impulse{15.f};
    float m_energy_max{1500.f};
    float m_energy_loss{1.1f}; // a second
    shared_str m_effect;

    float m_energy{};
    bool m_charged{};
    ObjectRef<CEntityAlive> m_victim;
    ObjectRef<CEntityAlive> m_touched; // the last one it reached: another one goes next
    xr_vector<IGameObject*> m_near; // the answer of the last look_around, of no use later
    u32 m_next_look{};

    void look_around();
    void choose_victim();
    static void on_contact(const SPHContactEvent& contact);

public:
    static constexpr pcstr part_name = "leaping";

    explicit Leaping(CGameObject& object) : ObjectPart(object) {}

    void load(pcstr section) override;
    void frame() override;
    void hit(SHit& hit) override;
    void body_made(CPhysicsShell& body) override;
    [[nodiscard]] bool can_be_taken() const override { return m_energy <= 0; }
};
} // namespace Parts
