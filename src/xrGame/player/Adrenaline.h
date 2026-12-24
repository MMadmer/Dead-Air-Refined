// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

class CActor;
class CSE_Abstract;

// Of the save's extension: how long an actor stays worked up.
struct SActorAdrenalineSaveState
{
    u32 sectionChecksum{};
    float remaining{};
    u16 objectId{u16(-1)};
};

// The player is worked up for a while: he sees wider, and less so as the time runs out.
class Adrenaline
{
    float m_left{}; // seconds

public:
    void set(float seconds);
    void step(float seconds) { m_left = std::max(m_left - seconds, 0.f); }
    [[nodiscard]] float left() const { return m_left; }
    [[nodiscard]] float view_scale() const { return 1.f + 0.01f * m_left; }

    // A save is read before there is anybody it was written for: its records wait here, each for the body that comes into the
    // level under its number.
    void take_from_save(const CActor& actor, u16 object);
    [[nodiscard]] static xr_vector<SActorAdrenalineSaveState> records();
    static void stage(const xr_vector<SActorAdrenalineSaveState>& records);
    static void forget_staged();
    static void forget_staged(const CSE_Abstract& object);
};
