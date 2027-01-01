// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Bullets a script has asked for. They wait for the start of the next frame, when no other thread flies the bullets of
// the level, and are from then on bullets like any other; what they strike, and they alone, is told to scripts.
#pragma once

#include "xrCore/xrCore.h"
#include "Common/world/ObjectHandle.h"

#include <optional>

class CBulletManager;

namespace combat
{
enum class Outcome : u8;
}

// So much a second, and never more at once than a second gives.
class Allowance
{
public:
    explicit Allowance(const float a_second) : m_a_second(a_second), m_left(a_second) {}

    [[nodiscard]] bool covers(const float amount, const float now)
    {
        m_left = std::min(m_left + std::max(now - m_at, 0.f) * m_a_second, m_a_second);
        m_at = now;
        return amount <= m_left;
    }
    void spend(const float amount) { m_left -= amount; }

private:
    float m_a_second;
    float m_left;
    float m_at{};
};

// The numbers are those of a weapon; the round has its own say in them, as in a weapon's.
struct ScriptShot
{
    Fvector from{};
    Fvector ahead{}; // of any length but none
    shared_str ammo;
    ObjectHandle owner;
    u16 weapon{ObjectHandle::no_id}; // none: the owner himself
    float speed{800.f}; // m/s
    float power{0.5f};
    float impulse{50.f};
    float distance{300.f};
    float air_resistance{1.f};
    float spread{}; // degrees
    u32 count{}; // 0: as many as the round holds
    std::optional<bool> tracer;

    static constexpr u32 most_bullets = 32;
    static constexpr float widest_spread = 45.f;
    void confine();
};

class ScriptBullets
{
public:
    // What is wrong with a section for a round; null for nothing.
    static pcstr flaw(const shared_str& ammo);

    // The number of the shot, which its events carry; 0 when whoever asks, or everybody together, has shot too much.
    // The round has no flaw.
    u32 fire(ScriptShot shot, const shared_str& by);
    void release(CBulletManager& bullets);
    void clear() { m_waiting.clear(); }

    // `part` is a bone of what was struck, and no matter for the level itself.
    void struck(u32 number, u16 object, int part, const Fvector& place, const Fvector& direction, float power,
        u16 material, combat::Outcome outcome);

private:
    struct Shooter
    {
        shared_str name;
        Allowance allowance;
    };
    struct Waiting
    {
        ScriptShot shot;
        u32 number;
    };

    static constexpr float of_one = 100.f; // bullets a second
    static constexpr float of_all = 300.f;
    static constexpr u32 told_a_frame = 64;

    xr_vector<Shooter> m_shooters;
    Allowance m_all{of_all};
    xr_vector<Waiting> m_waiting;
    RandomStream m_random;
    u32 m_last{};
    u32 m_told{};
};
