// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "place/anomaly/Show.h"

#include "object/GameObject.h"
#include "object/ParticlesObject.h"
#include "object/ParticlesPlayer.h"
#include "object/carried_sounds.h"
#include "object/light_fixture.h"

#include "Include/xrRender/KinematicsAnimated.h"
#include "xrEngine/FireLight.h"
#include "xrEngine/LightAnimLibrary.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "object/ShootingObject.h"
#include "xrEngine/env/Wind.h"
#include "xrEngine/Environment.h"
#include "place/extra_light.h"
#include "xrCore/Tuning.h"

namespace anomaly
{
namespace
{
// configs\engine\anomalies.ltx
struct Looks
{
    float particles_begin, particles_end, fire_burns_out;
    float hum_size, hum_size_most;
    float own_light, flash_fades, surge_radius;
    float blast_seen, blast_radius;
    Fvector2 blast_radius_bounds;
    float blast_strength;
    Fvector2 blast_strength_bounds;
    float seen_from, fire_seen_from;

    void Read(const Tuning::Section& in)
    {
        in(particles_begin, "particles_begin");
        in(particles_end, "particles_end");
        in(fire_burns_out, "fire_burns_out");
        in(hum_size, "hum_size");
        in(hum_size_most, "hum_size_most");
        in(own_light, "own_light");
        in(flash_fades, "flash_fades");
        in(surge_radius, "surge_radius");
        in(blast_seen, "blast_seen");
        in(blast_radius, "blast_radius");
        in(blast_radius_bounds, "blast_radius_bounds");
        in(blast_strength, "blast_strength");
        in(blast_strength_bounds, "blast_strength_bounds");
        in(seen_from, "seen_from");
        in(fire_seen_from, "fire_seen_from");
    }
};
const Tuning::Table<Looks> g_looks{"engine_anomaly_looks"};
} // namespace

class LiveEmitter : Noncopyable
{
public:
    LiveEmitter(const Emitter& said, const Stage& stage) : said(said), stage(stage) {}
    virtual ~LiveEmitter() = default;

    // Its moment has come.
    virtual void begin() = 0;
    // What lasts is over.
    virtual void end() {}
    // In every update, alive or not.
    virtual void run(const Steps&) {}

    const Emitter& said;
    bool alive{};

protected:
    Fvector place() const { return Fvector().add(stage.zone.Position(), said.offset); }

    const Stage& stage;
};

namespace
{
class LiveParticles final : public LiveEmitter
{
public:
    LiveParticles(const Emitter& said, const Stage& stage)
        : LiveEmitter(said, stage), m_name(std::get<ParticlesEmitter>(said.what).name)
    {
    }
    ~LiveParticles() override { CParticlesObject::Destroy(m_effect); }

    void begin() override
    {
        if (said.till)
            return;
        if (within_reach(1.f))
            play(CParticlesObject::Create(m_name.c_str(), TRUE));
    }

    void end() override
    {
        if (!m_effect)
            return;
        if (!stage.fire)
        {
            drop();
            return;
        }
        // The bed stops feeding the flame, what burns over it burns out, and the soaked wood steams on after that: all
        // of it is the effect's own, which is given the time for it.
        m_effect->Stop(TRUE);
        m_effect->PSI_SetLifeTime(g_looks->fire_burns_out);
        m_effect->SetAutoRemove(true);
        m_effect = nullptr;
    }

    // One that lasts is there while the camera may see it: a little before it does and a little after.
    void run(const Steps&) override
    {
        if (m_effect && !within_reach(g_looks->particles_end))
            drop();
        else if (alive && !m_effect && within_reach(g_looks->particles_begin))
            play(m_effect = CParticlesObject::Create(m_name.c_str(), FALSE));
        else if (m_effect && (stage.fire || stage.wanders))
            m_effect->UpdateParent(stand(), velocity());
    }

private:
    bool within_reach(float margin) const
    {
        const float reach = GEnv.Render->ParticlesReach() * margin;
        return reach <= 0.f || place().distance_to_sqr(Device.vCameraPosition) < _sqr(reach);
    }

    Fmatrix stand() const
    {
        Fmatrix place = stage.zone.XFORM();
        place.c.add(said.offset);
        return place;
    }

    const Fvector& velocity() const { return stage.fire ? env::frame().wind.surge : stage.velocity; }

    void play(CParticlesObject* effect) const
    {
        effect->UpdateParent(stand(), zero_vel);
        effect->Play(false);
    }

    void drop()
    {
        m_effect->Stop(FALSE);
        CParticlesObject::Destroy(m_effect);
    }

    shared_str m_name;
    CParticlesObject* m_effect{}; // of one that lasts
};

class LiveSound final : public LiveEmitter
{
public:
    LiveSound(const Emitter& said, const Stage& stage) : LiveEmitter(said, stage)
    {
        m_sound.create(std::get<SoundEmitter>(said.what).name.c_str(), st_Effect, sg_SourceType);
    }
    ~LiveSound() override { m_sound.destroy(); }

    void begin() override
    {
        m_sound.play_at_pos(nullptr, place(), said.till ? sm_Looped : 0);
        // A small zone hums whole, a wide field in its middle.
        if (said.till)
            m_sound.set_size(std::min(stage.zone.Radius() * g_looks->hum_size, g_looks->hum_size_most));
        if (stage.wanders)
            carry_sound(m_sound, stage.zone, said.offset);
    }

    void end() override { m_sound.stop(); }

private:
    ref_sound m_sound;
};

class LiveGlow final : public LiveEmitter
{
public:
    LiveGlow(const Emitter& said, const Stage& stage)
        : LiveEmitter(said, stage), m_glow(std::get<GlowEmitter>(said.what)), m_fire(m_glow.fire.value_or(stage.fire))
    {
        IRender_Light& light = m_light.create(IRender_Light::POINT);
        light.set_shadow(m_glow.shadow);
        if (m_glow.wide)
        {
            m_light.create_ambient(g_extra_light->strength, g_extra_light->reach).set_shadow(m_glow.shadow);
            m_light.set_bounce(g_looks->own_light);
        }
        if (const CLAItem* track = m_glow.track.size() ? LALib.FindItem(m_glow.track.c_str()) : nullptr)
            m_light.set_color(track, 1.f);
        else
            m_light.set_color(m_glow.color);
        m_light.follow(stage.zone, false);
        if (m_glow.volumetric)
        {
            light.set_volumetric(true);
            light.set_volumetric_quality(m_glow.beam.quality);
            light.set_volumetric_intensity(m_glow.beam.intensity);
            light.set_volumetric_distance(m_glow.beam.distance);
        }
    }

    void begin() override
    {
        shine();
        m_light.set(true);
    }

    void end() override { m_light.set(false); }

    void run(const Steps& steps) override
    {
        if (!alive)
            return;
        if (steps.whole())
            m_spread = m_glow.range_spread * ::Random.randF(-1.f, 1.f);
        shine();
    }

private:
    void shine()
    {
        const float strength = stage.strength;
        Fcolor tint(strength, strength, strength, 1.f);
        Fvector offset = said.offset;
        float range = m_glow.range + m_spread;
        if (m_fire)
        {
            const FireLightState fire = FireLight(Device.fTimeGlobal, stage.zone.ID(), m_glow.fire_size);
            FireLightTint(tint, fire);
            range = m_glow.range * fire.reach;
            offset.add(fire.offset);
        }
        m_light.set_range(range * strength);
        m_light.set_tint(tint);
        m_light.set_offset(offset);
    }

    const GlowEmitter& m_glow;
    LightFixture m_light;
    float m_spread{};
    bool m_fire;
};

class LiveFlash final : public LiveEmitter
{
public:
    LiveFlash(const Emitter& said, const Stage& stage)
        : LiveEmitter(said, stage), m_flash(std::get<FlashEmitter>(said.what))
    {
        m_light = GEnv.Render->light_create();
        m_light->set_shadow(m_flash.shadow);
        m_light->set_volumetric(m_flash.volumetric);
        m_light->set_volumetric_quality(m_flash.beam.quality);
        m_light->set_volumetric_intensity(m_flash.beam.intensity);
        m_light->set_volumetric_distance(m_flash.beam.distance);
    }

    void begin() override
    {
        if (m_flash.time <= 0.f)
            return;
        m_began = Device.dwTimeGlobal;
        shine(1.f);
        m_light->set_active(true);
    }

    void run(const Steps&) override
    {
        if (!m_light->get_active())
            return;
        const float left = 1.f - float(Device.dwTimeGlobal - m_began) / (m_flash.time * 1000.f);
        if (left > 0.f)
            shine(powf(left + EPS_L, g_looks->flash_fades));
        else
            m_light->set_active(false);
    }

private:
    void shine(float share)
    {
        m_light->set_color(m_flash.color.r * share, m_flash.color.g * share, m_flash.color.b * share);
        m_light->set_range(m_flash.range * share);
        m_light->set_position(place());
    }

    const FlashEmitter& m_flash;
    ref_light m_light;
    u32 m_began{};
};

class LiveWind final : public LiveEmitter
{
public:
    using LiveEmitter::LiveEmitter;

    void begin() override
    {
        const auto& [power, rise, fall] = std::get<WindEmitter>(said.what);
        env::WindSurge surge;
        surge.pos = place();
        surge.radius = g_looks->surge_radius * stage.zone.Radius();
        surge.strength = power;
        surge.rise = float(rise) * 0.001f;
        surge.fall = float(fall) * 0.001f;
        env::services().wind.Surge(surge);
    }
};

// The plants answer it as they do a blast.
class LiveBlast final : public LiveEmitter
{
public:
    using LiveEmitter::LiveEmitter;

    void begin() override
    {
        const Looks& looks = *g_looks;
        const Fvector middle = place();
        const Fvector2 &radius = looks.blast_radius_bounds, &strength = looks.blast_strength_bounds;
        if (middle.distance_to_sqr(Device.vCameraPosition) < _sqr(looks.blast_seen))
            env::services().wind.Impulse(middle,
                clampr(stage.zone.Radius() * looks.blast_radius, radius.x, radius.y),
                clampr(std::get<BlastEmitter>(said.what).power * looks.blast_strength, strength.x, strength.y));
    }
};

class LiveMotion final : public LiveEmitter
{
public:
    using LiveEmitter::LiveEmitter;

    void begin() override { play(stage.attack); }
    void end() override { play(stage.rest); }

private:
    void play(const MotionID& motion) const
    {
        if (motion.valid())
            smart_cast<IKinematicsAnimated*>(stage.zone.Visual())->PlayCycle(motion);
    }
};

template <typename Live>
std::unique_ptr<LiveEmitter> bring(const Emitter& said, const Stage& stage)
{
    return std::make_unique<Live>(said, stage);
}

std::unique_ptr<LiveEmitter> bring_to_life(const Emitter& said, const Stage& stage)
{
    struct
    {
        const Emitter& said;
        const Stage& stage;

        auto operator()(const ParticlesEmitter&) const { return bring<LiveParticles>(said, stage); }
        auto operator()(const SoundEmitter&) const { return bring<LiveSound>(said, stage); }
        auto operator()(const GlowEmitter&) const { return bring<LiveGlow>(said, stage); }
        auto operator()(const FlashEmitter&) const { return bring<LiveFlash>(said, stage); }
        auto operator()(const WindEmitter&) const { return bring<LiveWind>(said, stage); }
        auto operator()(const BlastEmitter&) const { return bring<LiveBlast>(said, stage); }
        auto operator()(const MotionEmitter&) const { return bring<LiveMotion>(said, stage); }
    } const by_kind{ said, stage };
    return std::visit(by_kind, said.what);
}
} // namespace

Show::Show(CGameObject& zone) : m_stage(zone) {}
Show::~Show() = default;

void Show::set_motions(MotionID rest, MotionID attack)
{
    m_stage.rest = rest;
    m_stage.attack = attack;
}

void Show::begin(const Archetype& kind)
{
    m_live.clear();
    m_said = kind.emitters;
    m_live.reserve(m_said->size());
    m_seen_from = g_looks->seen_from;
    for (const Emitter& emitter : *m_said)
    {
        m_live.push_back(bring_to_life(emitter, m_stage));
        if (const GlowEmitter* glow = std::get_if<GlowEmitter>(&emitter.what); glow && glow->fire.value_or(m_stage.fire))
            m_seen_from = g_looks->fire_seen_from;
    }
    m_place = m_stage.zone.Position();
}

void Show::end() { m_live.clear(); }

void Show::run(const Slice& slice, const Living& living, const Steps& steps, u32 dt)
{
    m_stage.strength = living.strength;
    if (m_stage.wanders && dt)
    {
        m_stage.velocity.sub(m_stage.zone.Position(), m_place).mul(1000.f / float(dt));
        m_place = m_stage.zone.Position();
    }

    for (const std::unique_ptr<LiveEmitter>& emitter : m_live)
    {
        const Emitter& said = emitter->said;
        const bool now = said.phases & only(slice.phase);
        if (!said.till)
        {
            if (now && slice.has(said.from))
                emitter->begin();
        }
        else
        {
            const Phases alive_in = std::holds_alternative<GlowEmitter>(said.what) ? living.lights : living.air;
            const bool alive = (said.phases & alive_in) && (!now || slice.meets(said.from, *said.till));
            if (alive != std::exchange(emitter->alive, alive))
                alive ? emitter->begin() : emitter->end();
        }
        emitter->run(steps);
    }
}

void mark(CGameObject& body, const shared_str& particles, u16 zone)
{
    if (CParticlesPlayer* player = particles.size() ? smart_cast<CParticlesPlayer*>(&body) : nullptr)
        player->StartParticles(particles, Fvector().set(0, 1, 0), zone);
}

void unmark(CGameObject& body, const shared_str& particles)
{
    if (CParticlesPlayer* player = particles.size() ? smart_cast<CParticlesPlayer*>(&body) : nullptr)
        player->StopParticles(particles, BI_NONE, true);
}
} // namespace anomaly
