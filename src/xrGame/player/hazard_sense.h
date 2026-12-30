// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/hazard_math.h"

#include "Common/Noncopyable.hpp"
#include "base/alife_space.h"

#include <array>

class CActor;
class ZonesInReach;

// The hazards round the actor as his instruments tell them: how strong each influence is where he stands, whether his
// protection holds, and the clicks of the detectors. The interface shows it, the danger's sound and scripts read it.
class HazardSense final : Noncopyable
{
public:
    // The influences that have an indicator and may be dangerous. Electricity is only heard.
    static constexpr u32 SHOWN = ALife::infl_psi + 1;

    struct Reading
    {
        hazard::Level level{};
        bool scripted{}; // stands for what a script says, not for what is there

        bool operator==(const Reading&) const = default;
    };

    HazardSense();
    ~HazardSense();

    // Once a frame, when the actor's place is known.
    void Update(CActor& actor);

    const Reading& Get(ALife::EInfluenceType type) const { return m_readings[type]; }
    // The needle of the dosimeter: 0..1.1.
    float Radiation() const { return m_power[ALife::infl_rad]; }

    // The clicks for zones; those for monsters are the PDA's.
    void SwitchClicks(bool on);
    // The time between the clicks for the nearest radioactive zone, 0 without one.
    float RadiationPeriod() const { return m_radiation_period; }

    // While scripts are in charge, an influence they have named reads what they said last.
    void PutScriptsInCharge(bool on);
    void SetByScript(CActor& actor, ALife::EInfluenceType type, float power);

private:
    using Powers = std::array<float, ALife::infl_max_count>;

    std::unique_ptr<ZonesInReach> m_zones;
    Powers m_reach{}; // metres from a zone's edge
    float m_farthest_reach{};
    std::array<float, SHOWN> m_threshold{};

    Powers m_power{};
    std::array<Reading, SHOWN> m_readings{};
    float m_search_in{}; // seconds until the zones around are looked for again
    float m_radiation_period{};
    bool m_clicks{};
    bool m_scripts_in_charge{};

    void HearMonsters(CActor& actor) const;
    void FeelZones(CActor& actor, float seconds);
};

// The section of the dosimeter. Nobody feels a dose: without one nothing in the hands or on the screen tells of it.
inline constexpr pcstr dosimeter = "geiger";
bool carries_dosimeter(const CActor& actor);

// The influence a hit is of, infl_max_count when it is of none.
ALife::EInfluenceType influence_of(ALife::EHitType hit);
