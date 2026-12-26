// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Value.h"

#include <algorithm>

namespace effects
{
namespace
{
struct TypeName
{
    std::string_view name;
    Type type;
};
constexpr TypeName type_names[]{{"float", types::number}, {"vec2", types::vec2}, {"vec3", types::vec3}, {"vec4", types::vec4}, {"color", types::vec4}, {"quat", types::vec4},
    {"int", types::whole}, {"bool", types::truth}};

constexpr Standard standards[]{
    // Of a particle.
    {"particle.position", types::vec3, {}},
    {"particle.velocity", types::vec3, {}},
    {"particle.age", types::number, {}},
    {"particle.lifetime", types::number, {1}},
    {"particle.normalized_age", types::number, {}},
    {"particle.mass", types::number, {1}},
    {"particle.color", types::vec4, {1, 1, 1, 1}},
    {"particle.size", types::vec2, {1, 1}},
    {"particle.rotation", types::number, {}},
    {"particle.rotation_rate", types::number, {}},
    {"particle.scale", types::vec3, {1, 1, 1}},
    {"particle.orientation", types::vec4, {0, 0, 0, 1}},
    {"particle.angular_velocity", types::vec3, {}},
    {"particle.facing", types::vec3, {0, 0, 1}},
    {"particle.alignment", types::vec3, {0, 1, 0}},
    {"particle.frame", types::number, {}},
    {"particle.camera_offset", types::number, {}},
    {"particle.material", types::vec4, {}},
    {"particle.mesh", types::whole, {}},
    {"particle.visible", types::whole, {}},
    {"particle.pivot", types::vec2, {0.5f, 0.5f}},
    {"particle.id", types::whole, {}},
    {"particle.ribbon", types::whole, {}},
    {"particle.ribbon_order", types::number, {}},
    {"particle.ribbon_width", types::number, {1}},
    {"particle.ribbon_twist", types::number, {}},
    {"particle.ribbon_facing", types::vec3, {}},
    {"particle.light_radius", types::number, {1}},
    {"particle.light_falloff", types::number, {1}},
    {"particle.decal_size", types::vec3, {1, 1, 1}},
    {"particle.resting", types::truth, {}},
    // Of one of a crowd: the seconds it has yet to live through and those of the step it is in, how far off its page is
    // taken to be, and what it has been called.
    {"particle.behind", types::number, {}},
    {"particle.step", types::number, {}},
    {"particle.level", types::whole, {}},
    {"particle.signals", types::whole, {}},
    {"particle.signal_place", types::vec3, {}},
    {"particle.signal_power", types::number, {}},
    // What the modules for crowds go by: where it wants to go and how far that is, the ground it stands on, how the others
    // push it, how much room it takes, which of its motions it is in and how far.
    {"particle.goal", types::vec3, {}},
    {"particle.way_left", types::number, {-1}},
    {"particle.node", types::whole, {}},
    {"particle.push", types::vec3, {}},
    {"particle.radius", types::number, {0.3f}},
    {"particle.motion", types::whole, {}},
    {"particle.phase", types::number, {}},
    {"particle.lane", types::whole, {}},
    {"particle.lane_at", types::number, {}},
    {"particle.place", types::whole, {}},
    {"particle.waits", types::number, {}},
    {"particle.is_there", types::truth, {}},
    // What the modules of a stage leave for the one that moves the particles.
    {"transient.force", types::vec3, {}},
    {"transient.drag", types::number, {}},
    {"transient.steady_force", types::vec3, {}}, // of the forces, what stays the same all through the tick, as weight does
    {"transient.most_speed", types::number, {}}, // 0 for none
    {"transient.torque", types::vec3, {}},
    {"transient.wish", types::vec3, {}}, // the velocity an agent wants, all its reasons together
    {"transient.rotational_drag", types::number, {}},
    // Of an emitter and of the whole effect.
    {"emitter.age", types::number, {}},
    {"emitter.loop_age", types::number, {}},
    {"emitter.normalized_loop_age", types::number, {}},
    {"emitter.loop_duration", types::number, {1}},
    {"emitter.loop_delay", types::number, {}},
    {"emitter.loops", types::whole, {}},
    {"emitter.state", types::whole, {}},
    {"emitter.spawn_scale", types::number, {1}},
    {"emitter.count", types::whole, {}},
    {"emitter.distance_left", types::number, {}},
    {"emitter.spawn_left", types::number, {}},
    {"system.age", types::number, {}},
    {"system.loop_age", types::number, {}},
    {"system.normalized_loop_age", types::number, {}},
    {"system.loop_duration", types::number, {1}},
    {"system.loop_delay", types::number, {}},
    {"system.loops", types::whole, {}},
    {"system.state", types::whole, {}},
    // What the engine says of the frame and of the place the effect plays at.
    {"engine.dt", types::number, {}},
    {"engine.time", types::number, {}},
    {"engine.tick", types::whole, {}},
    {"engine.position", types::vec3, {}},
    {"engine.previous_position", types::vec3, {}},
    {"engine.velocity", types::vec3, {}},
    {"engine.rotation", types::vec4, {0, 0, 0, 1}},
    {"engine.scale", types::vec3, {1, 1, 1}},
    {"engine.camera_position", types::vec3, {}},
    {"engine.camera_forward", types::vec3, {0, 0, 1}},
    {"engine.camera_up", types::vec3, {0, 1, 0}},
    {"engine.camera_right", types::vec3, {1, 0, 0}},
    {"engine.camera_distance", types::number, {}},
    {"engine.unseen_time", types::number, {}},
    {"engine.seed", types::whole, {}},
    {"engine.quality", types::whole, {}},
    {"engine.wind", types::vec3, {}},
    {"engine.open_wind", types::vec3, {}}, // what the weather blows where nothing is in its way, without its gusts
    {"engine.gusts", types::vec3, {}},     // how far their field has gone, along x and z, and how far they turn the wind, radians
    {"engine.exposure", types::number, {1}}, // how much of the wind reaches the effect
    {"engine.between", types::number, {1}}, // of the last two ticks, for what is drawn
    {"engine.stopping", types::truth, {}},
    {"engine.middle", types::vec3, {}}, // of the box all its particles were in
    {"engine.radius", types::number, {}},
};
} // namespace

std::optional<Type> type_named(const std::string_view name)
{
    const auto found = std::ranges::find(type_names, name, &TypeName::name);
    return found == std::end(type_names) ? std::nullopt : std::optional(found->type);
}

std::string name_of(const Type type) { return std::string(std::ranges::find(type_names, type, &TypeName::type)->name); }

const Layout::Entry* Layout::find(const std::string_view name) const
{
    const auto found = std::ranges::find(entries, name, &Entry::name);
    return found == entries.end() ? nullptr : &*found;
}

const Layout::Entry& Layout::add(const std::string_view name, const Type type)
{
    if (const Entry* known = find(name))
        return *known;
    entries.push_back({std::string(name), type, slots});
    slots += type.width;
    return entries.back();
}

const Standard* find_standard(const std::string_view name)
{
    const auto found = std::ranges::find(standards, name, &Standard::name);
    return found == std::end(standards) ? nullptr : &*found;
}

std::span<const Standard> standard_names() { return standards; }
} // namespace effects
