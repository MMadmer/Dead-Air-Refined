// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "player/hazard_sense.h"
#include "player/PlayerData.h"

#include "player/Actor.h"
#include "player/ActorCondition.h"
#include "item/ActorHelmet.h"
#include "item/CustomOutfit.h"
#include "item/Inventory.h"
#include "item/PDA.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "place/zones_in_reach.h"
#include "object/condition/Vitals.h"
#include "place/CustomZone.h"
#include "item/detector_signal.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "object/HudSound.h"
#include "item/InventoryOwner.h"
#include "xrEngine/Feel_Touch.h"
#include "base/inventory_space.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\hazard_instruments.ltx
struct Instruments
{
    shared_str zones;
    std::array<shared_str, ALife::infl_max_count> sections;
    float reach, threshold, unknown_reach, below_eyes, look_every, most, least;

    void Read(const Tuning::Section& in)
    {
        in(zones, "zones");
        in(sections, "sections");
        in(reach, "reach");
        in(threshold, "threshold");
        in(unknown_reach, "unknown_reach");
        in(below_eyes, "below_eyes");
        in(look_every, "look_every");
        in(most, "most");
        in(least, "least");
    }
};
const Tuning::Table<Instruments> g_instruments{"engine_hazard_instruments"};

constexpr std::array<ALife::EHitType, HazardSense::SHOWN> HITS{ ALife::eHitTypeRadiation, ALife::eHitTypeBurn,
    ALife::eHitTypeChemicalBurn, ALife::eHitTypeTelepatic };

float protection_from(CActor& actor, ALife::EHitType hit)
{
    float protection = actor.GetProtection_ArtefactsOnBelt(hit);
    if (CCustomOutfit* outfit = actor.GetOutfit())
        protection += outfit->GetDefHitTypeProtection(hit);
    if (CHelmet* helmet = smart_cast<CHelmet*>(actor.inventory().ItemFromSlot(HELMET_SLOT)))
        protection += helmet->GetDefHitTypeProtection(hit);

    const CActorCondition& conditions = actor.conditions();
    switch (hit)
    {
    case ALife::eHitTypeRadiation: protection += conditions.Boosted(eBoostRadiationProtection); break;
    case ALife::eHitTypeChemicalBurn: protection += conditions.Boosted(eBoostChemicalBurnProtection); break;
    case ALife::eHitTypeTelepatic: protection += conditions.Boosted(eBoostTelepaticProtection); break;
    default: break;
    }
    return protection;
}
} // namespace

ALife::EInfluenceType influence_of(ALife::EHitType hit)
{
    switch (hit)
    {
    case ALife::eHitTypeRadiation: return ALife::infl_rad;
    case ALife::eHitTypeLightBurn:
    case ALife::eHitTypeBurn: return ALife::infl_fire;
    case ALife::eHitTypeChemicalBurn: return ALife::infl_acid;
    case ALife::eHitTypeTelepatic: return ALife::infl_psi;
    case ALife::eHitTypeShock: return ALife::infl_electra;
    default: return ALife::infl_max_count;
    }
}

HazardSense::HazardSense() : m_zones(std::make_unique<ZonesInReach>())
{
    const Instruments& instruments = *g_instruments;
    m_zones->load(instruments.zones.c_str(), "zone");

    for (u32 type = 0; type < ALife::infl_max_count; ++type)
    {
        float& reach = m_reach[type];
        reach = pSettings->read_if_exists<float>(instruments.sections[type].c_str(), "zone_radius", instruments.reach);
        if (reach <= 0.f)
            reach = instruments.reach;
        m_farthest_reach = std::max(m_farthest_reach, reach);
    }
    for (u32 type = 0; type < SHOWN; ++type)
        m_threshold[type] =
            pSettings->read_if_exists<float>(instruments.sections[type].c_str(), "threshold", instruments.threshold);
}

HazardSense::~HazardSense() = default;

void HazardSense::Update(CActor& actor)
{
    const float seconds = Device.fTimeDelta;
    HearMonsters(actor);

    const float left = hazard::fade(seconds);
    for (float& power : m_power)
    {
        power *= left;
        if (power < g_instruments->least)
            power = 0.f;
    }

    CActorCondition& conditions = actor.conditions();
    const float ground = conditions.GetInjuriousMaterialDamage() / conditions.GetZoneMaxPower(ALife::infl_rad);
    m_power[ALife::infl_rad] = std::max(m_power[ALife::infl_rad], clampr(ground, 0.f, g_instruments->most));
    FeelZones(actor, seconds);

    for (u32 number = 0; number < SHOWN; ++number)
    {
        Reading& reading = m_readings[number];
        if (m_scripts_in_charge && reading.scripted)
            continue;

        const auto type = ALife::EInfluenceType(number);
        const float power = m_power[number];
        const float protection = power < EPS ? 0.f : protection_from(actor, HITS[number]);
        reading = { hazard::judge(power, protection, m_threshold[number]) };
        conditions.SetZoneDanger(
            reading.level == hazard::Level::Danger ? (power - protection) / conditions.GetZoneMaxPower(type) : 0.f, type);
    }
}

void HazardSense::HearMonsters(CActor& actor) const
{
    CPda* pda = actor.GetPDA();
    if (!pda)
        return;

    for (IGameObject* object : pda->feel_touch)
    {
        CBaseMonster* monster = smart_cast<CBaseMonster*>(object);
        if (monster && monster->g_Alive())
            monster->play_detector_sound();
    }
}

void HazardSense::FeelZones(CActor& actor, float seconds)
{
    const Instruments& instruments = *g_instruments;
    Fvector place = actor.Position();
    place.y += actor.CameraHeight();

    m_search_in -= seconds;
    if (m_search_in <= 0.f)
    {
        m_search_in = instruments.look_every;
        m_zones->look_around(place, m_farthest_reach);
    }

    place.y -= instruments.below_eyes;
    m_radiation_period = 0.f;
    for (ZonesInReach::Found& found : *m_zones)
    {
        CCustomZone* const zone = found.thing;
        const ALife::EInfluenceType type = influence_of(zone->GetHitType());
        const bool known = type != ALife::infl_max_count;

        float distance, radius;
        zone->CalcDistanceTo(place, distance, radius);
        const float power = clampr(zone->PowerAt(place), 0.f, instruments.most);
        if (known)
            m_power[type] = std::max(m_power[type], power);

        found.signal.period = hazard::click_period(found.kind->periods.x, found.kind->periods.y, distance, radius,
            known ? m_reach[type] : instruments.unknown_reach, power);
        if (type == ALife::infl_rad && (!m_radiation_period || found.signal.period < m_radiation_period))
            m_radiation_period = found.signal.period;

        if (found.signal.due(seconds) && m_clicks)
            HUD_SOUND_ITEM::PlaySound(found.kind->sound, Fvector{}, nullptr, true);
    }
}

void HazardSense::SwitchClicks(bool on) { m_clicks = on; }

bool carries_dosimeter(const CActor& actor) { return actor.inventory().GetItemFromInventory(g_player->dosimeter); }

void HazardSense::PutScriptsInCharge(bool on)
{
    m_scripts_in_charge = on;
    for (Reading& reading : m_readings)
        reading.scripted = false;
}

void HazardSense::SetByScript(CActor& actor, ALife::EInfluenceType type, float power)
{
    if (u32(type) >= SHOWN)
        return;

    // A script's power is a share of the zone's highest, and so is the protection it is held against.
    CActorCondition& conditions = actor.conditions();
    const float protection = protection_from(actor, HITS[type]) / conditions.GetZoneMaxPower(type);
    m_readings[type] = { hazard::judge(power, protection, m_threshold[type]), true };
    conditions.SetZoneDanger(m_readings[type].level == hazard::Level::Danger ? power - protection : 0.f, type);
}
