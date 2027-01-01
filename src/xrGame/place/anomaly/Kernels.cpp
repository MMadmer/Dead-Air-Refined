// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "place/anomaly/Kernels.h"
#include "place/anomaly/Show.h"

#include "player/Actor.h"
#include "object/CharacterPhysicsSupport.h"
#include "place/CustomZone.h"
#include "object/PHDestroyableNotificate.h"
#include "object/PHMovementControl.h"
#include "place/TeleWhirlwind.h"
#include "object/entity_alive.h"
#include "base/section_defs.h"
#include "base/section_reader.h"

#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Tuning.h"
#include "xrEngine/xr_collide_form.h"
#include "xrPhysics/PHUpdateObject.h"
#include "xrPhysics/PhysicsShell.h"
#include "creature/ai/monsters/telekinesis.h"
#include "place/anomaly/Archetype.h"
#include "Common/math/Volume.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "object/PhysicsShellHolder.h"
#include "object/space_restrictor.h"
#include "xrEngine/env/Wind.h"
#include "xrEngine/env/WindSources.h"
#include "xrEngine/Environment.h"

namespace anomaly
{
namespace
{
// configs\engine\anomalies.ltx
struct Forces
{
    float strike_aside, mire_speed;
    u32 dose_every, dose_most;
    float weightless_lift;

    void Read(const Tuning::Section& in)
    {
        in(strike_aside, "strike_aside", 0.f);
        in(mire_speed, "mire_speed");
        in(dose_every, "dose_every", 1);
        in(dose_most, "dose_most");
        in(weightless_lift, "weightless_lift");
    }
};
const Tuning::Table<Forces> g_forces{"engine_anomaly_forces"};

struct Whirling
{
    float player_core;
    u32 lets_go_after;
    float tears_player_at, rest_lift;
    float air_seen, air_radius, air_strength;
    Fvector2 air_strength_bounds;
    float air_rise, air_fall;

    void Read(const Tuning::Section& in)
    {
        in(player_core, "player_core");
        in(lets_go_after, "lets_go_after");
        in(tears_player_at, "tears_player_at");
        in(rest_lift, "rest_lift");
        in(air_seen, "air_seen");
        in(air_radius, "air_radius");
        in(air_strength, "air_strength");
        in(air_strength_bounds, "air_strength_bounds");
        in(air_rise, "air_rise");
        in(air_fall, "air_fall");
    }
};
const Tuning::Table<Whirling> g_whirling{"engine_anomaly_whirl"};

// Up and aside.
Fvector burst_direction()
{
    const float aside = g_forces->strike_aside;
    const float x = ::Random.randF(-aside, aside);
    const float y = ::Random.randF(.0f, 1.f);
    const float z = ::Random.randF(-aside, aside);
    return Fvector{x, y, z}.normalize();
}

CPHMovementControl* movement_of(const Contact& contact)
{
    CCharacterPhysicsSupport* support = contact.creature ? contact.creature->character_physics_support() : nullptr;
    return support ? support->movement() : nullptr;
}

template <typename Act>
void each(xr_vector<Contact>& contacts, Act&& act)
{
    for (Contact& contact : contacts)
        if (!contact.object->getDestroy())
            act(contact);
}

class Burst : public Kernel
{
public:
    using Kernel::Kernel;

    void run(const Slice& slice, const Steps& steps) override
    {
        if (burst(slice) || slice.phase == Phase::Idle || !zone.kind().steady_power)
            return;
        each_answered([&](Contact& contact) {
            const float power = *zone.kind().steady_power * zone.Strength(distance_to(contact), zone.Radius());
            for (u32 step = 0; step < steps.whole(); ++step)
                zone.HitBody(contact, burst_direction(), power);
        });
    }

protected:
    template <typename Act>
    void each_answered(Act&& act)
    {
        each(zone.Contacts(), [&](Contact& contact) {
            if (contact.body && !contact.ignored)
                act(contact);
        });
    }

    void strike_all()
    {
        each_answered([&](Contact& contact) {
            zone.Strike(contact, burst_direction(), zone.Power(distance_to(contact), zone.Radius()));
        });
    }

    bool burst(const Slice& slice)
    {
        if (slice.phase != Phase::Blowout || !slice.has(zone.kind().burst))
            return false;
        strike_all();
        return true;
    }

    // From the middle of the anomaly to the surface of the body.
    virtual float distance_to(const Contact& contact) const
    {
        return std::max(contact.object->Position().distance_to(zone.Middle()) - contact.object->Radius(), 0.f);
    }
};

// Grows on the ground or hangs from above: its strength depends on the distance along the ground alone.
class Overgrowth : public Burst
{
public:
    using Burst::Burst;

    void run(const Slice& slice, const Steps&) override { burst(slice); }

protected:
    float distance_to(const Contact& contact) const override
    {
        return contact.object->Position().distance_to_xz(zone.Middle());
    }
};

struct HairsDef
{
    HairsDef(const CInifile& ini, const shared_str& section)
    {
        const SectionReader read(ini, section);
        read(speed, "min_speed_to_react");
    }

    float speed{}; // m/s, at which it notices one who passes
};

class Hairs final : public Overgrowth
{
public:
    using Overgrowth::Overgrowth;

    void load(const shared_str& section) override { m_def = &def_of<HairsDef>(section); }

    bool wakes(bool) const override
    {
        return std::ranges::any_of(zone.Contacts(), [&](const Contact& contact) {
            CPHMovementControl* movement = movement_of(contact);
            return movement && movement->GetVelocityActual() > m_def->speed;
        });
    }

private:
    const HairsDef* m_def{};
};

struct MireDef
{
    MireDef(const CInifile& ini, const shared_str& section)
    {
        const SectionReader read(ini, section);
        speed = g_forces->mire_speed;
        read(speed, "max_velocity_in_zone");
    }

    float speed; // m/s, the highest one has inside
};

class Mire final : public Overgrowth, private CPHUpdateObject
{
public:
    using Overgrowth::Overgrowth;

    void load(const shared_str& section) override { m_def = &def_of<MireDef>(section); }
    void leaving() override { Deactivate(); }

    void changed(Phase, Phase to) override
    {
        if (to == Phase::Blowout)
            Activate();
        else
            Deactivate();
    }

    void run(const Slice& slice, const Steps& steps) override
    {
        burst(slice);
        if (slice.phase == Phase::Blowout)
            for (u32 step = 0; step < steps.whole(); ++step)
                strike_all();
    }

private:
    void PhTune(float) override
    {
        const float reach = zone.Radius() * zone.kind().reach;
        for (const Contact& contact : zone.Contacts())
            if (CPHMovementControl* movement = movement_of(contact); movement && distance_to(contact) < reach)
                movement->SetVelocityLimit(m_def->speed);
    }
    void PhDataUpdate(float) override {}

    const MireDef* m_def{};
};

struct WhirlDef
{
    WhirlDef(const CInifile& ini, const shared_str& section)
    {
        const SectionReader read(ini, section);
        read(lift, "throw_in_impulse");
        read(draw, "throw_in_impulse_alive");
        read(core, "blowout_radius_percent");
        player_core = g_whirling->player_core;
        read(player_core, "actor_blowout_radius_percent");
        read(height, "tele_height");
        read(holds, "time_to_tele");
        read(rests, "tele_pause");
        read(marks.small, "tele_particles_small");
        read(marks.big, "tele_particles_big");
        read(tearing, "tearing_particles");
        read(torn, "torn_particles");
        read(torn_sound, "body_tearing_sound");
        read(throw_out, "throw_out_impulse");
    }

    float lift{}; // the strength it holds bodies with in a blowout
    float draw{}; // m/s, what it gives a creature toward its middle in a step
    float core{}; // the share of the radius inside which the blowout strikes
    float player_core;
    float height{}; // m over the middle, where bodies are held
    u32 holds{}; // ms, how long the things lying in it hang in the air between the blowouts, and lie again
    u32 rests{};
    BodyParticles marks; // on what hangs
    shared_str tearing, torn; // particles on a body as it is torn, and on what is left
    shared_str torn_sound;
    float throw_out{};
};

class Whirl final : public Kernel
{
public:
    using Kernel::Kernel;

    void load(const shared_str& section) override
    {
        m_def = &def_of<WhirlDef>(section);
        m_hold.set_destroing_particles(m_def->tearing);
        m_hold.set_throw_power(m_def->throw_out);
        if (m_def->torn_sound.size())
            m_torn_sound.create(m_def->torn_sound.c_str(), st_Effect, sg_SourceType);
    }

    void spawned() override
    {
        m_hold.SetCenter(Fvector().add(zone.Position(), Fvector().set(0.f, m_def->height, 0.f)));
        m_hold.SetOwnerObject(&zone);
    }

    void leaving() override
    {
        m_hold.deactivate();
        m_hold.clear_impacts();
    }

    void think() override { m_hold.schedule_update(); }

    bool takes(CGameObject& object) const override { return smart_cast<CPhysicsShellHolder*>(&object); }
    bool about_its_place() const override { return true; }

    void entered(Contact& contact) override
    {
        const Clock& clock = zone.Life();
        if (clock.phase() == Phase::Blowout && clock.time() < zone.kind().burst)
            seize(contact);
    }

    void changed(Phase from, Phase to) override
    {
        if (from == Phase::Blowout && to != Phase::Blowout)
            m_hold.clear_deactivate();
        else if (from != Phase::Blowout && to == Phase::Blowout)
            each(zone.Contacts(), [&](Contact& contact) { seize(contact); });
    }

    void run(const Slice& slice, const Steps& steps) override
    {
        if (slice.phase == Phase::Idle)
            lift_and_drop(slice.till - slice.from);
        if (slice.phase != Phase::Blowout)
            return;

        const bool bursts = slice.has(zone.kind().burst);
        each(zone.Contacts(), [&](Contact& contact) { draw_or_throw(contact, bursts, steps); });
        if (bursts)
            m_hold.deactivate();
        move_air(slice);
    }

    void torn(CPHDestroyableNotificate* notice) override
    {
        CPhysicsShellHolder* body = notice->PPhysicsShellHolder();
        Fvector direction;
        float impulse;
        m_hold.draw_out_impact(direction, impulse);
        mark(*body, m_def->torn, zone.ID());
        m_torn_sound.play_at_pos(nullptr, m_hold.Center());
        zone.HitBody(*body, Fvector().set(1.f, 0.f, 1.f), 0.f, impulse, ALife::eHitTypeExplosion);
    }

private:
    void seize(Contact& contact)
    {
        m_hold.activate(contact.body, m_def->lift, m_def->height, g_whirling->lets_go_after);
    }

    void draw_or_throw(Contact& contact, bool bursts, const Steps& steps)
    {
        Fvector middle;
        contact.body->Center(middle);
        Fvector inward = Fvector().sub(zone.Position(), middle);
        float distance = inward.magnitude();
        if (fis_zero(distance))
            inward.set(0.f, 1.f, 0.f);
        else
            inward.div(distance);

        const bool player = contact.object->cast_actor();
        const float core = (player ? m_def->player_core : m_def->core) * zone.Radius();
        if (distance <= core)
        {
            if (bursts)
            {
                zone.Strike(contact, inward, zone.Power(distance, zone.Radius()));
                return;
            }
            distance = core;
        }

        if (!contact.creature || !contact.creature->g_Alive())
            return;
        // It tears a creature all the while it draws it in; the player only when little is left of him.
        if (!player || contact.creature->GetfHealth() <= g_whirling->tears_player_at)
            for (u32 step = 0; step < steps.whole(); ++step)
                zone.HitBody(*contact.body, inward, zone.Power(distance, zone.Radius()), 0.f, zone.GetHitType());
        if (CPHMovementControl* movement = movement_of(contact))
        {
            const float strength = zone.Strength(distance, zone.Radius());
            movement->AddControlVel(inward.mul(m_def->draw * _sqr(_sqr(strength)) * strength), steps.share());
        }
    }

    void lift_and_drop(u32 dt)
    {
        m_hangs += dt;
        if (m_hangs <= m_def->holds)
            return;

        const auto things = [&](bool held, auto&& act) {
            each(zone.Contacts(), [&](Contact& contact) {
                if (contact.body->PPhysicsShell() && m_hold.is_active_object(contact.body) == held)
                    act(*contact.body, m_def->marks.of(contact.small));
            });
        };
        things(true, [&](CPhysicsShellHolder& body, const shared_str& particles) {
            m_hold.deactivate(&body);
            unmark(body, particles);
        });
        if (m_hangs <= m_def->holds + m_def->rests)
            return;

        m_hangs = 0;
        things(false, [&](CPhysicsShellHolder& body, const shared_str& particles) {
            m_hold.activate(&body, g_whirling->rest_lift, m_def->height, m_def->holds);
            mark(body, particles, zone.ID());
        });
    }

    // Until it bursts; the burst itself throws the air out.
    void move_air(const Slice& slice) const
    {
        const Whirling& whirl = *g_whirling;
        const std::optional<float>& strength = zone.kind().air;
        if (!strength || slice.till >= zone.kind().burst ||
            zone.Position().distance_to_sqr(Device.vCameraPosition) > _sqr(whirl.air_seen))
            return;
        env::WindSource air;
        air.shape = env::WindSource::Shape::vortex;
        air.pos = zone.Position();
        air.radius = whirl.air_radius * zone.Radius();
        air.height = zone.Radius();
        air.strength = clampr(*strength * whirl.air_strength, whirl.air_strength_bounds.x, whirl.air_strength_bounds.y);
        air.rise = whirl.air_rise;
        air.fall = whirl.air_fall;
        env::services().wind.Hold(zone.ID() + 1u, air);
    }

    const WhirlDef* m_def{};
    CTeleWhirlwind m_hold;
    ref_sound m_torn_sound;
    u32 m_hangs{}; // ms, of the lifting and lying of what is in it
};

class Dose final : public Kernel
{
public:
    using Kernel::Kernel;

    bool takes(CGameObject& object) const override { return object.cast_actor(); }
    bool harms_creatures() const override { return false; }

    void run(const Slice& slice, const Steps&) override
    {
        const u32 period = g_forces->dose_every, most = g_forces->dose_most;
        if (slice.phase != Phase::Blowout || !slice.has(zone.kind().burst))
            return;
        each(zone.Contacts(), [&](Contact& contact) {
            const u32 due = portions_due(contact.dosed, Device.dwTimeGlobal, period, most);
            const float power = zone.PowerAt(contact.object->Position());
            if (power < EPS)
                return;
            for (u32 portion = 0; portion < due; ++portion)
                zone.HitBody(*contact.object, Fvector{}, power * float(period) * 0.001f, 0.f, zone.GetHitType(), BI_NONE);
        });
    }

    // Of a zone of several shapes, the nearest one has it; a box weakens to its corners.
    float power_at(const Fvector& point) const override
    {
        const CCF_Shape* form = static_cast<const CCF_Shape*>(zone.GetCForm());
        const Fvector place = form->to_volume(point);
        float distance;
        const Volume::Part* part = form->volume().nearest(place, distance);
        return part ? zone.Power(place.distance_to(part->centre()), part->radius()) : 0.f;
    }
};

class Weightless final : public Kernel
{
public:
    using Kernel::Kernel;

    bool wakes(bool) const override { return false; }
    void entered(Contact& contact) override { weigh(contact, false); }
    void left(Contact& contact) override { weigh(contact, true); }

    // What was asleep or was handed to physics since has its weight back. A thing without weight is borne up as well.
    void run(const Slice&, const Steps& steps) override
    {
        const float lift = g_forces->weightless_lift;
        for (Contact& contact : zone.Contacts())
        {
            weigh(contact, false);
            if (CPhysicsShell* const shell = contact.ignored ? nullptr : shell_of(contact))
                shell->applyImpulse(Fvector{0.f, 1.f, 0.f}, lift * steps.share());
        }
    }

private:
    static CPhysicsShell* shell_of(const Contact& contact)
    {
        CPhysicsShell* const shell =
            contact.body && !contact.object->getDestroy() ? contact.body->PPhysicsShell() : nullptr;
        return shell && shell->isActive() ? shell : nullptr;
    }

    void weigh(const Contact& contact, bool weight) const
    {
        if (!contact.body || contact.object->getDestroy() || (contact.ignored && !weight))
            return;
        if (CPhysicsShell* const shell = shell_of(contact))
        {
            shell->set_ApplyByGravity(weight, this);
            return;
        }
        if (contact.dead)
            return;
        if (CPHMovementControl* movement = movement_of(contact))
            movement->SetApplyGravity(weight, this);
    }
};
} // namespace

float Kernel::power_at(const Fvector& point) const
{
    float distance, radius;
    zone.CalcDistanceTo(point, distance, radius);
    return zone.Power(distance, radius);
}

std::unique_ptr<Kernel> make_kernel(Force force, CCustomZone& zone)
{
    switch (force)
    {
    case Force::burst: return std::make_unique<Burst>(zone);
    case Force::hairs: return std::make_unique<Hairs>(zone);
    case Force::mire: return std::make_unique<Mire>(zone);
    case Force::whirl: return std::make_unique<Whirl>(zone);
    case Force::dose: return std::make_unique<Dose>(zone);
    case Force::weightless: return std::make_unique<Weightless>(zone);
    default: return std::make_unique<Kernel>(zone);
    }
}
} // namespace anomaly
