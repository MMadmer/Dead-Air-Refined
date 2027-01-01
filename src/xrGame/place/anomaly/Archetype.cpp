// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"
#include "place/anomaly/Archetype.h"
#include "place/anomaly/Rules.h"
#include "base/section_reader.h"
#include "base/alife_space.h"

namespace anomaly
{
namespace
{
constexpr pcstr phase_names[]{ "idle", "awaking", "blowout", "accumulate", "disabled" };
static_assert(std::size(phase_names) == size_t(Phase::Count));

template <typename Read>
void each_item(pcstr list, Read&& item_read)
{
    string256 item;
    for (int i = 0, count = _GetItemCount(list); i < count; ++i)
        if (_GetItem(list, i, item); *item)
            item_read(item);
}

// ms; a length or a moment below nought is nought, and one of a time without an end is said by -1.
u32 read_time(const SectionReader& read, pcstr key, u32 absent = 0)
{
    std::optional<s32> value;
    read(value, key);
    return value ? u32(std::max(*value, 0)) : absent;
}

u32 read_term(const SectionReader& read, pcstr key)
{
    std::optional<s32> value;
    read(value, key);
    return value && *value != -1 ? u32(std::max(*value, 0)) : endless;
}

// A moment of the blowout past its end is its end, which never comes: the anomaly is in the next phase by then.
u32 read_moment(const SectionReader& read, pcstr key, u32 length)
{
    const u32 moment = read_time(read, key);
    if (moment <= length)
        return moment;
    Msg("! ERROR: invalid '%s' in '%s'", key, read.section());
    return length;
}

void read_beam(Beam& beam, const SectionReader& read)
{
    read(beam.quality, "light_volumetric_quality");
    read(beam.intensity, "light_volumetric_intensity");
    read(beam.distance, "light_volumetric_distance");
}

FlashEmitter read_flash(const SectionReader& read)
{
    FlashEmitter flash;
    read(flash.color, "light_color");
    read(flash.range, "light_range");
    read(flash.time, "light_time");
    read(flash.shadow, "light_shadow");
    read(flash.volumetric, "light_volumetric");
    read_beam(flash.beam, read);
    return flash;
}

// The keys `prefix` begins.
GlowEmitter read_glow(const SectionReader& read, pcstr prefix)
{
    string64 key;
    const auto named = [&](pcstr name) { return strconcat(sizeof(key), key, prefix, name); };
    GlowEmitter glow;
    glow.range_spread = g_rules->glow_spread;
    glow.fire_size = g_rules->fire_size;
    read(glow.track, named("_anim"));
    read(glow.color, named("_color"));
    read(glow.range, named("_range"));
    read(glow.range_spread, named("_range_delta"));
    read(glow.shadow, named("_shadow"));
    read(glow.volumetric, named("_volumetric"));
    read(glow.fire, named("_flicker"));
    read(glow.fire_size, named("_fire_size"));
    read(glow.wide, "use_extra_light");
    read_beam(glow.beam, read);
    return glow;
}

Phases read_phases(const SectionReader& read)
{
    Phases phases = 0;
    each_item(read.text("phases"), [&](pcstr name) {
        const Phase phase = phase_by_name(name);
        if (phase == Phase::Count)
            Msg("! [%s]: there is no phase '%s'", read.section(), name);
        else
            phases |= only(phase);
    });
    return phases ? phases : while_enabled;
}

// An emitter with a section of its own, which `emitters` of the anomaly names.
std::optional<Emitter> read_emitter(const CInifile& ini, const shared_str& section)
{
    if (!ini.section_exist(section))
    {
        Msg("! there is no emitter [%s]", section.c_str());
        return {};
    }

    const SectionReader read(ini, section);
    const std::string_view kind = read.text("kind");
    Emitter emitter;
    if (kind == "particles")
        emitter.what = ParticlesEmitter{ read.text("particles") };
    else if (kind == "sound")
        emitter.what = SoundEmitter{ read.text("sound") };
    else if (kind == "light")
        emitter.what = read_glow(read, "light");
    else if (kind == "flash")
        emitter.what = read_flash(read);
    else if (kind == "wind")
    {
        WindEmitter wind;
        read(wind.power, "wind_power");
        wind.rise = read_time(read, "wind_rise", g_rules->wind_rise);
        wind.fall = read_time(read, "wind_fall", g_rules->wind_fall);
        emitter.what = wind;
    }
    else if (kind == "blast")
    {
        BlastEmitter blast;
        read(blast.power, "wind_power");
        emitter.what = blast;
    }
    else
    {
        Msg("! [%s]: '%s' is no kind of an emitter", section.c_str(), read.text("kind"));
        return {};
    }

    emitter.phases = read_phases(read);
    emitter.from = read_time(read, "from");
    // A light lasts, particles and a sound may.
    if (kind == "light" || (read.has("till") && (kind == "particles" || kind == "sound")))
        emitter.till = read_term(read, "till");
    read(emitter.offset, "offset");
    return emitter;
}

// What the keys of the anomaly's own section show it by.
void read_own_emitters(EmitterList& list, const SectionReader& read, const Archetype& kind)
{
    const auto standing = [&](auto&& what, float height = 0.f) {
        list.push_back({ what, while_enabled, 0, endless, { 0.f, height, 0.f } });
    };
    const auto once = [&](Phase phase, u32 moment, auto&& what, float height = 0.f) {
        list.push_back({ what, only(phase), moment, {}, { 0.f, height, 0.f } });
    };
    const auto particles = [&](pcstr key, auto&& add) {
        if (const shared_str name = read.text(key); name.size())
            add(ParticlesEmitter{ name });
    };
    const auto sound = [&](pcstr key, auto&& add) {
        if (const shared_str name = read.text(key); name.size())
            add(SoundEmitter{ name });
    };
    const auto at_the_start_of = [&](Phase phase) { return [&, phase](auto&& what) { once(phase, 0, what); }; };

    sound("idle_sound", standing);
    particles("idle_particles", standing);
    bool wanted = false;
    read(wanted, "idle_light");
    if (wanted)
    {
        float height = 0.f;
        read(height, "idle_light_height");
        standing(read_glow(read, "idle_light"), height);
    }

    particles("awake_particles", at_the_start_of(Phase::Awaking));
    sound("awake_sound", at_the_start_of(Phase::Awaking));
    particles("accum_particles", at_the_start_of(Phase::Accumulate));
    sound("accum_sound", at_the_start_of(Phase::Accumulate));

    const u32 length = kind.lengths[size_t(Phase::Blowout)];
    const auto in_blowout = [&](pcstr key) {
        return [&, moment = read_moment(read, key, length)](auto&& what) { once(Phase::Blowout, moment, what); };
    };
    particles("blowout_particles", in_blowout("blowout_particles_time"));
    sound("blowout_sound", in_blowout("blowout_sound_time"));

    wanted = false;
    read(wanted, "blowout_light");
    if (const u32 moment = read_moment(read, "blowout_light_time", length); wanted)
    {
        float height = 0.f;
        read(height, "light_height");
        once(Phase::Blowout, moment, read_flash(read), height);
    }

    wanted = false;
    read(wanted, "blowout_wind");
    if (wanted)
    {
        const u32 start = read_time(read, "blowout_wind_time_start");
        const u32 peak = read_time(read, "blowout_wind_time_peak");
        u32 end = read_time(read, "blowout_wind_time_end");
        R_ASSERT3(start < peak && peak < end, "The wind of a blowout rises before it falls", read.section());
        // It ends with the blowout at the latest.
        if (length)
            end = std::clamp(end, peak + 1, std::max(peak + 1, length - 1));
        WindEmitter wind;
        read(wind.power, "blowout_wind_power");
        wind.rise = peak - start;
        wind.fall = end - peak;
        once(Phase::Blowout, start, wind);
        once(Phase::Blowout, kind.burst, BlastEmitter{ wind.power });
    }

    if (read.has("attack_animation_start"))
        list.push_back({ MotionEmitter{}, only(Phase::Blowout), read_time(read, "attack_animation_start"),
            read_term(read, "attack_animation_end") });
    // It goes out.
    particles("disabled_particles", at_the_start_of(Phase::Disabled));
    sound("disabled_sound", at_the_start_of(Phase::Disabled));
}

Births read_births(const SectionReader& read)
{
    Births births;
    read(births.chance, "artefact_spawn_probability");
    read(births.push, "throw_out_power");
    read(births.height, "artefact_spawn_height");
    read(births.particles, "artefact_spawn_particles");
    read(births.sound, "artefact_born_sound");
    return births;
}
} // namespace

pcstr name_of(Phase phase) { return phase_names[size_t(phase)]; }

Phase phase_by_name(std::string_view name)
{
    const auto found = std::ranges::find_if(phase_names, [&](pcstr known) { return name == known; });
    return Phase(found - std::begin(phase_names));
}

Archetype::Archetype(const CInifile& ini, const shared_str& section)
{
    const SectionReader read(ini, section);

    if (read.has("force"))
    {
        force = force_by_name(read.text("force"));
        if (!force)
            Msg("! [%s] force: there is no '%s', the anomaly keeps the one of its class", read.section(), read.text("force"));
    }

    // The phases round a blowout are never skipped: what they begin with is always seen and heard.
    lengths[size_t(Phase::Idle)] = endless;
    lengths[size_t(Phase::Awaking)] = std::max(read_time(read, "awaking_time"), 1u);
    lengths[size_t(Phase::Blowout)] = read_time(read, "blowout_time");
    lengths[size_t(Phase::Accumulate)] = std::max(read_time(read, "accamulate_time"), 1u);
    lengths[size_t(Phase::Disabled)] = endless;
    burst = read_moment(read, "blowout_explosion_time", lengths[size_t(Phase::Blowout)]);
    read(once, "blowout_once");

    read(ignores_dead, "ignore_nonalive");
    read(ignores_alive, "ignore_alive");
    read(ignores_small, "ignore_small");
    read(ignores_big, "ignore_big");
    read(ignores_artefacts, "ignore_artefacts");
    answers_for = read_term(read, "disable_time");
    answers_small_for = read_term(read, "disable_time_small");
    marks_for = read_term(read, "disable_idle_time");

    hit_type = ALife::g_tfString2HitType(read.has("hit_type") ? read.text("hit_type") : g_rules->hit_type.c_str());
    read(power, "max_start_power");
    read(attenuation, "attenuation");
    read(reach, "effective_radius");
    read(impulse, "hit_impulse_scale");
    bool steady = false;
    read(steady, "use_secondary_hit");
    if (steady)
        read(steady_power.emplace(), "secondary_hit_power");

    EmitterList list;
    read_own_emitters(list, read, *this);
    each_item(read.text("emitters"), [&](pcstr name) {
        if (std::optional<Emitter> emitter = read_emitter(ini, name))
            list.push_back(std::move(*emitter));
    });
    emitters = std::make_shared<const EmitterList>(std::move(list));
    bool blows = false;
    read(blows, "blowout_wind");
    if (blows)
        read(air.emplace(), "blowout_wind_power");

    read(entrance.small, "entrance_small_particles");
    read(entrance.big, "entrance_big_particles");
    read(strike.small, "hit_small_particles");
    read(strike.big, "hit_big_particles");
    read(marks.small, "idle_small_particles");
    read(marks.big, "idle_big_particles");
    read(marks_stay, "idle_particles_dont_stop");
    read(entrance_sound, "entrance_sound");
    read(strike_sound, "hit_sound");
    read(bolt_particles, "bolt_entrance_particles");

    read(screen_effect, "postprocess");
    read(blurs_far, "pick_dof_effector");

    bool gives_birth = false;
    read(gives_birth, "spawn_blowout_artefacts");
    if (gives_birth)
        births = read_births(read);

    read(anomaly_type, "ef_anomaly_type");
    read(weapon_type, "ef_weapon_type");
}
} // namespace anomaly
