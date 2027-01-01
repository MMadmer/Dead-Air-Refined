#pragma once

#include "place/CustomZone.h"

namespace anomaly { struct Living; }

class CParticlesObject;

// A fire flares up and goes out over a few seconds; the rain puts it out, and it thaws the snow round it.
class CZoneCampfire : public CCustomZone
{
    using inherited = CCustomZone;

public:
    CZoneCampfire();
    ~CZoneCampfire() override;

    void net_Destroy() override;
    void load(IReader& input_packet) override;
    void shedule_Update(u32 dt) override;
    bool AlwaysTheCrow() override { return fading() || inherited::AlwaysTheCrow(); }
    bool FeltByCreatures() const override { return false; }

    void ZoneEnable() override;
    void ZoneDisable() override;

    void turn_on_script();
    void turn_off_script() { ZoneDisable(); }
    bool is_on() const { return m_lit; }
    // Whether that is out of a save or of an earlier visit to the level; else nobody has seen the fire yet.
    bool is_remembered() const { return m_remembered; }
    //  Whether lighting this one would take right now. Exported so the NPC scheme that sends a
    //  stalker to light a fire can ask before it sends him, instead of him fiddling with a fire
    //  that will refuse.
    bool can_turn_on() const;

    //  The snow round the fire (da_snow_deformers.cpp): every campfire on the level, and how far a lit one has
    //  thawed it, 0 .. 1.
    static const xr_vector<CZoneCampfire*>& all();
    // Whether what falls there now is enough to put out a fire under the open sky.
    static bool rain_puts_out(const Fvector& place);
    float snow_melt() const { return m_snow_melt < 0.f ? (m_lit ? 1.f : 0.f) : m_snow_melt; }
    void set_snow_melt(float melt) { m_snow_melt = clampr(melt, 0.f, 1.f); } // QA (qa_snow_fire_melt)

protected:
    void live(u32 dt) override;
    bool restless() const override { return fading() || inherited::restless(); }
    anomaly::Living living() const override;

private:
    bool fading() const { return m_fire != (m_lit ? 1.f : 0.f); }
    // The flames come up after the kindling has caught, and do not fall at once.
    bool flames() const;
    void put_kindling_out();
    void douse(float seconds);
    //  Nothing solid between the fire and the sky.
    bool under_sky() const;

    bool m_lit{ true };
    bool m_remembered{};
    float m_fire{ 1.f }; // how much of it burns, 0 .. 1
    CParticlesObject* m_kindling{}; // while it is being lit
    //  How long it has been raining on this fire without a break, seconds.
    float m_rain_soak{};
    //  How far the fire has thawed the snow round it (-1: not yet updated; a fire found burning has burned a while).
    float m_snow_melt{ -1.f };
};
