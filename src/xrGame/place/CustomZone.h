#pragma once

#include "object/PHDestroyable.h"
#include "object/space_restrictor.h"

#include "place/anomaly/Archetype.h"
#include "place/anomaly/Kernels.h"
#include "place/anomaly/Show.h"
#include "object/triggers/TriggerWorld.h"
#include "place/anomaly/Cycle.h"
#include "xrEngine/ObjectRef.h"

class CGameObject;
class CPHDestroyableNotificate;
class CSE_Abstract;
struct GameEvent;
struct SHit;

class CArtefact;
class CZoneEffector;

// An anomaly on the level. What it is comes from its section, once for all of a kind (anomaly::Archetype); what it does to
// the objects inside is its kernel, which its class names or its section in place of that; how it is seen and heard is its
// show. Here is the object itself: who is inside, the phase of its life, and the ties to the level.
//
// Near the camera it lives every frame, further off with its schedule: the phases, the steps of its forces and the moments
// of its show come out the same.
class CCustomZone : public CSpaceRestrictor, public TriggerVolume, public CPHDestroyableNotificator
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

    bool feel_touch_on_contact(IGameObject* O) override;

    void Center(Fvector& C) const override;
    void NotificateDestroy(CPHDestroyableNotificate* notice) override { m_kernel->torn(notice); }
    void OnEvent(const GameEvent& event) override;
    // A bullet.
    void Hit(SHit* pHDS) override;

    CCustomZone* cast_custom_zone() override { return this; }
    TriggerVolume* cast_trigger_volume() override { return this; }
    bool IsVisibleForZones() override { return false; }
    u32 ef_anomaly_type() const override { return kind().anomaly_type; }
    u32 ef_weapon_type() const override { return kind().weapon_type; }

    virtual void ZoneEnable() { change(Phase::Idle); }
    virtual void ZoneDisable() { change(Phase::Disabled); }
    bool IsEnabled() const { return m_life.phase() != Phase::Disabled; }
    const anomaly::Clock& Life() const { return m_life; }

    const anomaly::Archetype& kind() const { return *m_kind; }
    ALife::EHitType GetHitType() const { return kind().hit_type; }
    bool HarmsCreatures() const override { return m_kernel->harms_creatures(); }
    // Whether they feel it when they are told to (g_ai_die_in_anomaly).
    virtual bool FeltByCreatures() const { return HarmsCreatures(); }

    float GetMaxPower() const { return m_power; }
    void SetMaxPower(float power) { m_power = power; }
    // The share of its power at a distance from the middle of a shape of the radius, and the power itself.
    float Strength(float distance, float radius) const
    {
        return anomaly::strength_at(distance, radius * kind().reach, kind().attenuation);
    }
    float Power(float distance, float radius) const { return m_power * Strength(distance, radius) * Growth(); }
    // The power one standing there would meet.
    float PowerAt(const Fvector& point) const { return m_kernel->power_at(point); }
    // What the age of the Zone makes of its power (docs/dead-air/LIFE.md, 12): a factor of every blow.
    // The power the level or a script gave stays as it is.
    float Growth() const;
    // To the middle of the nearest of its shapes, whose radius that is.
    void CalcDistanceTo(const Fvector& P, float& dist, float& radius) const;
    // Of its bounding sphere.
    Fvector Middle() const;

    // For its kernel.
    xr_vector<Contact>& Contacts() { return m_contacts; }
    // A blow for the body's whole mass; one that is felt leaves a mark and a sound.
    void Strike(Contact& contact, const Fvector& direction, float power);
    // The steady blow: the power as the section has it, before the growth.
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

    bool takes(IGameObject* thing) override;
    void entered(IGameObject* thing) override;
    void left(IGameObject* thing) override;

    bool near_camera() const { return m_near; }

    anomaly::Show m_show;
    std::unique_ptr<anomaly::Kernel> m_kernel;

private:
    void live_on();
    void go_on_to(Phase phase);
    void become(Phase phase);
    void set_near(bool on);
    void refresh_show();
    void follow_hours();
    void attend(u32 dt);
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
    std::optional<Phase> m_asked; // the last phase it was told to go to, until the word comes
    anomaly::Steps m_steps;
    u32 m_lived{}; // until then, on the clock of the game
    float m_power{ 100.f };

    xr_vector<Contact> m_contacts;
    bool m_stirred{}; // it answers somebody inside
    bool m_called{}; // it answers somebody who came since its last turn, whether he is inside still or not

    bool m_near{ true };
    bool m_always_near{};

    // On and off by turns, ms; one that has no hours is always on.
    struct
    {
        u32 on{}, off{}, shift{};
        u32 since{};
    } m_hours;

    u32 m_owner_id{ u32(-1) }; // of who laid it: its blows are his
    bool m_laid{}; // by somebody, whether he is still there or not
    ObjectWatch m_owner; // by his id: he may come after the zone
    void OwnerGone(IGameObject*) { m_owner_id = u32(-1); }

    std::unique_ptr<CZoneEffector> m_screen_effect;
    ref_sound m_entrance_sound, m_strike_sound, m_birth_sound;
    xr_vector<ObjectRef<CArtefact>> m_artefacts; // it holds, to throw out
};
