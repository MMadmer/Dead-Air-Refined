#pragma once

#include "space_restrictor.h"

#include "anomaly/Archetype.h"
#include "anomaly/Kernels.h"
#include "anomaly/Show.h"

#include "xrEngine/Feel_Touch.h"

class CArtefact;
class CZoneEffector;

// An anomaly on the level. What it is comes from its section, once for all of a kind (anomaly::Archetype); what it does to
// the objects inside is its kernel, which its class names; how it is seen and heard is its show. Here is the object itself:
// who is inside, the phase of its life, and the ties to the level.
//
// Near the camera it lives every frame, further off with its schedule: the phases, the steps of its forces and the moments
// of its show come out the same.
class CCustomZone : public CSpaceRestrictor, public Feel::Touch
{
    using inherited = CSpaceRestrictor;

public:
    using Contact = anomaly::Contact;
    using Phase = anomaly::Phase;

    explicit CCustomZone(anomaly::Force force = anomaly::Force::none);
    ~CCustomZone() override;

    void Load(LPCSTR section) override;
    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;

    void save(NET_Packet& output_packet) override;
    void load(IReader& input_packet) override;

    void UpdateCL() override;
    void shedule_Update(u32 dt) override;
    bool register_schedule() const override { return true; }
    bool AlwaysTheCrow() override;

    void feel_touch_new(IGameObject* O) override;
    void feel_touch_delete(IGameObject* O) override;
    bool feel_touch_contact(IGameObject* O) override;
    bool feel_touch_on_contact(IGameObject* O) override;

    void OnEvent(const GameEvent& event) override;
    // A bullet.
    void Hit(SHit* pHDS) override;

    CCustomZone* cast_custom_zone() override { return this; }
    bool IsVisibleForZones() override { return false; }
    u32 ef_anomaly_type() const override { return kind().anomaly_type; }
    u32 ef_weapon_type() const override { return kind().weapon_type; }

    virtual void ZoneEnable() { change(Phase::Idle); }
    virtual void ZoneDisable() { change(Phase::Disabled); }
    bool IsEnabled() const { return m_life.phase() != Phase::Disabled; }
    const anomaly::Clock& Life() const { return m_life; }

    const anomaly::Archetype& kind() const { return *m_kind; }
    ALife::EHitType GetHitType() const { return kind().hit_type; }
    // Whether creatures have a reason to keep out of it.
    bool HarmsCreatures() const { return m_kernel->harms_creatures(); }
    // Whether they feel it when they are told to (g_ai_die_in_anomaly).
    virtual bool FeltByCreatures() const { return HarmsCreatures(); }

    float GetMaxPower() const { return m_power; }
    void SetMaxPower(float power) { m_power = power; }
    // The share of its power at a distance from the middle of a shape of the radius, and the power itself.
    float Strength(float distance, float radius) const
    {
        return anomaly::strength_at(distance, radius * kind().reach, kind().attenuation);
    }
    float Power(float distance, float radius) const { return m_power * Strength(distance, radius); }
    // The power one standing there would meet.
    float PowerAt(const Fvector& point) const { return m_kernel->power_at(point); }
    // To the middle of the nearest of its shapes, whose radius that is.
    void CalcDistanceTo(const Fvector& P, float& dist, float& radius) const;
    // Of its bounding sphere.
    Fvector Middle() const;

    // For its kernel.
    xr_vector<Contact>& Contacts() { return m_contacts; }
    // A blow for the body's whole mass; one that is felt leaves a mark and a sound.
    void Strike(Contact& contact, const Fvector& direction, float power);
    void HitBody(Contact& contact, const Fvector& direction, float power);
    void HitBody(CGameObject& object, const Fvector& direction, float power, float impulse, ALife::EHitType type,
        u16 bone = 0);

protected:
    // `dt`: ms since the last time.
    virtual void live(u32 dt);
    // Whether it has anything to do in every frame while the camera is near.
    virtual bool restless() const { return IsEnabled(); }
    // One that moves by itself takes its new place.
    virtual void wander(u32 /*dt*/) {}
    // It was enabled or disabled.
    virtual void turned(bool /*on*/) {}
    virtual anomaly::Living living() const;
    void change(Phase phase);

    bool near_camera() const { return m_near; }

    anomaly::Show m_show;
    std::unique_ptr<anomaly::Kernel> m_kernel;

private:
    void live_on();
    void become(Phase phase);
    void set_near(bool on);
    void refresh_show();
    void follow_hours();
    void feel_contacts(u32 dt);
    void release_contacts();
    void enter(Contact& contact);
    void leave(Contact& contact);
    void show_entrance(Contact& contact);
    void show_bolt();
    void unmark(Contact& contact);
    void update_screen_effect();

    void bear_artefact();
    void throw_out(CArtefact& artefact);

    const anomaly::Archetype* m_kind{};
    anomaly::Clock m_life;
    anomaly::Steps m_steps;
    u32 m_lived{}; // until then, on the clock of the game
    float m_power{ 100.f };

    xr_vector<Contact> m_contacts;
    bool m_stirred{}; // it answers somebody inside

    bool m_near{ true };
    bool m_always_near{};

    // On and off by turns, ms; one that has no hours is always on.
    struct
    {
        u32 on{}, off{}, shift{};
        u32 since{};
    } m_hours;

    u32 m_owner_id{ u32(-1) }; // of who laid it: its blows are his
    ObjectWatch m_owner; // by his id: he may come after the zone
    void OwnerGone(IGameObject*) { m_owner_id = u32(-1); }

    std::unique_ptr<CZoneEffector> m_screen_effect;
    ref_sound m_entrance_sound, m_strike_sound, m_birth_sound;
    xr_vector<ObjectRef<CArtefact>> m_artefacts; // it holds, to throw out
};
