// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once
#include "IColisiondamageInfo.h"
#include <utility>

class IPhysicsShellHolder;
struct SGameMtl;

// The hardest blow a character has taken since the game asked for it, and whose it was.
class CPHCharacterDamage final : public ICollisionDamageInfo
{
    static constexpr float least_blow = 1.f; // m/s, that is more than a touch

public:
    // How the character and what it meets go at the point of the contact, along the normal into the character.
    struct Blow
    {
        Fvector point, normal;
        float own{}, own_mass{};
        float other{}, other_mass{};
        const SGameMtl* material{}; // of the other
        IPhysicsShellHolder* holder{}; // whose the other is; none for the level
    };

    float own_factor{1.f}; // the share of the energy the character loses that harms it

    void SetHolder(IPhysicsShellHolder* holder) { m_holder = holder; }
    void SetHitType(ALife::EHitType type) { m_type = type; }
    // Nothing has happened to the character yet.
    void Clear();
    void TakeStanding(const Blow& blow); // from what does not move
    void TakeMoving(const Blow& blow);
    bool Waits() const { return m_speed > least_blow; } // for the game to ask

    // The speed is spent by the one who asks.
    float ContactVelocity() const override { return std::exchange(m_speed, 0.f); }
    void HitDir(Fvector& dir) const override { dir.set(m_direction); }
    const Fvector& HitPos() const override { return m_point; }
    u16 DamageInitiatorID() const override;
    IGameObject* DamageInitiator() const override;
    ALife::EHitType HitType() const override { return m_type; }
    ICollisionHitCallback* HitCallback() const override { return m_callback; }
    void Reinit() override;
    void SetInitiated() override { m_initiated = true; }
    bool IsInitiated() const override { return m_initiated; }
    bool GetAndResetInitiated() override { return std::exchange(m_initiated, false); }

private:
    void Take(float speed, const Blow& blow);

    IPhysicsShellHolder* m_holder{};
    ICollisionHitCallback* m_callback{};
    Fvector m_point{}, m_direction{};
    mutable float m_speed{};
    ALife::EHitType m_type{ALife::eHitTypeStrike};
    u16 m_object{u16(-1)};
    bool m_initiated{};
};
