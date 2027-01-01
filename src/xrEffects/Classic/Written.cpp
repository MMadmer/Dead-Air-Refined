// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "Definitions.h"

#include "xrCore/Tuning.h"

#include <cstring>
#include <format>

namespace effects::classic
{
namespace
{
enum class Shape : u32
{
    Point,
    Line,
    Triangle,
    Plane,
    Box,
    Sphere,
    Cylinder,
    Cone,
    Blob,
    Disc,
    Rectangle,
};

struct Domain
{
    Shape shape;
    Fvector p1, p2, u, v;
    float outer, inner;
    float outer2, inner2; // their squares; the second is 1 over the axis' square of a cylinder, the density of a blob
};
static_assert(sizeof(Domain) == 68);

constexpr std::string_view fires = "da_fire\\"; // and a preset: the effect of its cells

struct ClassicEffects
{
    float tick; // seconds
    u32 most;

    void Read(const Tuning::Section& in)
    {
        in(tick, "tick", 0.001f);
        in(most, "most", 1);
    }
};
const Tuning::Table<ClassicEffects> g_classic{"engine_classic_effects"};

// How a preset becomes an effect (configs\engine\simulated_fires.ltx).
struct FireBox
{
    std::array<float, 2> cells, plume_cells;
    float preset_cells, below, edge, tick, warm_tick, unseen, distance, overlap, bed_of_radius;
    float far_coarser, least_bed, plume_wide, plume_of_box, plume_high, plume_below;

    void Read(const Tuning::Section& in)
    {
        in(cells, "cells", 2.f, 256.f);
        in(plume_cells, "plume_cells", 2.f, 256.f);
        in(far_coarser, "far_coarser", 1.f);
        in(preset_cells, "preset_cells");
        in(below, "below");
        in(edge, "edge");
        in(tick, "tick", 0.001f);
        in(warm_tick, "warm_tick", 0.001f);
        in(unseen, "unseen");
        in(distance, "distance");
        in(overlap, "overlap");
        in(bed_of_radius, "bed_of_radius");
        in(least_bed, "least_bed");
        in(plume_wide, "plume_wide");
        in(plume_of_box, "plume_of_box");
        in(plume_high, "plume_high");
        in(plume_below, "plume_below");
    }
};
const Tuning::Table<FireBox> g_fire_box{"engine_simulated_fire_box"};

struct FireFactors
{
    float catches, blows, smoulders, rise, swirl, heat_fades, heat_goes, burns, smoke;
    float swells, glows, power_more, hottest, detail, brightest, crisp, edges;

    void Read(const Tuning::Section& in)
    {
        in(catches, "catches");
        in(blows, "blows");
        in(smoulders, "smoulders");
        in(rise, "rise");
        in(swirl, "swirl");
        in(heat_fades, "heat_fades");
        in(heat_goes, "heat_goes");
        in(burns, "burns");
        in(smoke, "smoke");
        in(swells, "swells");
        in(glows, "glows");
        in(power_more, "power_more");
        in(hottest, "hottest");
        in(detail, "detail");
        in(brightest, "brightest");
        in(crisp, "crisp");
        in(edges, "edges");
    }
};
const Tuning::Table<FireFactors> g_fire_factors{"engine_simulated_fire_factors"};

struct FirePlume
{
    float edges, detail, detail_size, detail_rise, lobe, absorbs, flame_over;

    void Read(const Tuning::Section& in)
    {
        in(edges, "edges");
        in(detail, "detail");
        in(detail_size, "detail_size");
        in(detail_rise, "detail_rise");
        in(lobe, "lobe");
        in(absorbs, "absorbs");
        in(flame_over, "flame_over");
    }
};
const Tuning::Table<FirePlume> g_fire_plume{"engine_simulated_fire_plume"};

struct BlastBox
{
    std::array<float, 2> cells;
    float far_coarser, below, tick, far_tick, distance, sheltered, brightest, crisp, detail, detail_size, detail_rise;

    void Read(const Tuning::Section& in)
    {
        in(cells, "cells", 2.f, 256.f);
        in(far_coarser, "far_coarser", 1.f);
        in(below, "below");
        in(tick, "tick", 0.001f);
        in(far_tick, "far_tick", 0.001f);
        in(distance, "distance");
        in(sheltered, "sheltered");
        in(brightest, "brightest");
        in(crisp, "crisp");
        in(detail, "detail");
        in(detail_size, "detail_size");
        in(detail_rise, "detail_rise");
    }
};
const Tuning::Table<BlastBox> g_blast_box{"engine_simulated_blast"};

struct BlastFactors
{
    float swells, speed, rise, weigh, churns, heat_fades, heat_goes;

    void Read(const Tuning::Section& in)
    {
        in(swells, "swells");
        in(speed, "speed");
        in(rise, "rise");
        in(weigh, "weigh");
        in(churns, "churns");
        in(heat_fades, "heat_fades");
        in(heat_goes, "heat_goes");
    }
};
const Tuning::Table<BlastFactors> g_blast_factors{"engine_simulated_blast_factors"};

std::string say(const float number) { return std::isfinite(number) ? std::format("{}", number) : number > 0 ? "1e30" : "0"; }
std::string say(const Fvector& v) { return std::format("({}, {}, {})", say(v.x), say(v.y), say(v.z)); }
std::string say(const bool truth) { return truth ? "true" : "false"; }

// The numbers of one action in their order.
class Record
{
    const std::byte* m_at;

public:
    explicit Record(const std::byte* const at) : m_at(at) {}
    template <typename Taken>
    Taken take()
    {
        Taken made;
        std::memcpy(&made, m_at, sizeof(Taken));
        m_at += sizeof(Taken);
        return made;
    }
    std::string number() { return say(take<float>()); }
    std::string vector() { return say(take<Fvector>()); }
};

enum Action : u32
{
    Avoid,
    Bounce,
    CallList,
    CopyVertex,
    Damping,
    Explosion,
    Follow,
    Gravitate,
    Gravity,
    Jet,
    KillOld,
    MatchVelocity,
    Move,
    OrbitLine,
    OrbitPoint,
    RandomAccel,
    RandomDisplace,
    RandomVelocity,
    Restore,
    Sink,
    SinkVelocity,
    Source,
    SpeedLimit,
    TargetColor,
    TargetSize,
    TargetRotate,
    TargetRotateAgain,
    TargetVelocity,
    TargetVelocityAgain,
    Vortex,
    Turbulence,
    Scatter,
    actions_count,
};
constexpr u32 whole_target_color = 36;
// Behind the flags and the type, which every one begins with; 0 for a call of another list, which no file the game reads holds.
constexpr u32 sizes[actions_count]{88, 88, 0, 12, 28, 40, 20, 20, 20, 100, 16, 20, 8, 44, 32, 76, 76, 76, 12, 80, 80, 380, 16,
    whole_target_color, 32, 24, 24, 24, 24, 44, 36, 32};

enum Flags : u32
{
    turns = 1u << 1,
    single_size = 1u << 29,
    silent = 1u << 30,
};

struct Step
{
    Action action;
    u32 flags;
    const std::byte* record; // behind the flags and the type
    bool lacks_times = false;
};

class Writer
{
    const Definitions& m_definitions;
    const bool m_local;
    std::string& m_why;
    std::string m_text;

    template <typename... Given>
    void line(const std::format_string<Given...> form, Given&&... given)
    {
        m_text += "    ";
        std::format_to(std::back_inserter(m_text), form, std::forward<Given>(given)...);
        m_text += '\n';
    }

    // ---------------------------------------------------------------------------------------------------- Domains

    static std::string point_in(const Domain& d)
    {
        const std::string p = say(d.p1), a = say(d.p2), u = say(d.u), v = say(d.v);
        const std::string outer = say(d.outer), inner = say(d.inner);
        switch (d.shape)
        {
        case Shape::Line: return std::format("classic_line({}, {})", p, a);
        case Shape::Triangle: return std::format("classic_triangle({}, {}, {})", p, u, v);
        case Shape::Rectangle: return std::format("classic_rectangle({}, {}, {})", p, u, v);
        case Shape::Box: return std::format("classic_box({}, {})", p, a);
        case Shape::Sphere: return std::format("classic_sphere({}, {}, {})", p, outer, inner);
        case Shape::Cylinder: return std::format("classic_cylinder({}, {}, {}, {}, {}, {}, 0)", p, a, u, v, outer, inner);
        case Shape::Cone: return std::format("classic_cylinder({}, {}, {}, {}, {}, {}, 1)", p, a, u, v, outer, inner);
        case Shape::Blob: return std::format("classic_blob({}, {})", p, outer);
        case Shape::Disc: return std::format("classic_disc({}, {}, {}, {}, {})", p, u, v, outer, inner);
        default: return p;
        }
    }
    static std::string placed(const Domain& d, const bool with_turn)
    {
        return d.shape == Shape::Box ? std::format("classic_placed_box({}, {}, {})", say(d.p1), say(d.p2), say(with_turn)) :
                                       std::format("classic_place({}, {})", point_in(d), say(with_turn));
    }
    static std::string turned(const Domain& d, const bool with_turn)
    {
        return d.shape == Shape::Box ? std::format("(classic_placed_box({}, {}, {}) - classic_place((0, 0, 0), true))", say(d.p1), say(d.p2), say(with_turn)) :
                                       std::format("classic_way({}, {})", point_in(d), say(with_turn));
    }
    static std::string is_in(const Domain& d, const std::string_view at, const bool with_turn)
    {
        const std::string p = say(d.p1), a = say(d.p2), t = say(with_turn);
        switch (d.shape)
        {
        case Shape::Box: return std::format("classic_in_box({}, {}, {}, {})", at, p, a, t);
        case Shape::Plane: return std::format("classic_before_plane({}, {}, {}, {})", at, p, a, t);
        case Shape::Sphere: return std::format("classic_in_sphere({}, {}, {}, {}, {})", at, p, say(d.outer2), say(d.inner2), t);
        case Shape::Cylinder:
        case Shape::Cone:
            return std::format("classic_in_cylinder({}, {}, {}, {}, {}, {}, {}, {})", at, p, a, say(d.shape == Shape::Cone ? _sqr(d.outer) : d.outer2), say(_sqr(d.inner)), say(d.inner2),
                d.shape == Shape::Cone ? 1 : 0, t);
        case Shape::Blob: return std::format("classic_in_blob({}, {}, {}, {}, {})", at, p, say(d.inner), say(d.inner2), t);
        default: return "false";
        }
    }

    // ---------------------------------------------------------------------------------------------------- Actions

    // Whether an action begins here: its type stands before its record and once more in it, behind the flags.
    static bool begins(const std::span<const std::byte> bytes)
    {
        u32 words[3];
        if (bytes.size() < sizeof(words))
            return false;
        std::memcpy(words, bytes.data(), sizeof(words));
        return words[0] == words[2] && words[0] < actions_count && sizes[words[0]];
    }

    std::vector<Step> steps_of(const Sprite& sprite)
    {
        std::vector<Step> steps;
        const std::span<const std::byte> list = sprite.actions;
        if (list.empty())
            return steps;
        const auto wrong = [&](std::string what) {
            m_why = std::format("the action list of '{}' {}", sprite.name, what);
            return std::vector<Step>{};
        };
        if (list.size() < sizeof(u32))
            return wrong("holds no action count");
        u32 count = 0;
        std::memcpy(&count, list.data(), sizeof(count));
        size_t at = sizeof(u32);
        for (u32 k = 0; k < count; ++k)
        {
            if (list.size() - at < sizeof(u32))
                return wrong(std::format("ends before action {} of {}", k + 1, count));
            u32 type = 0;
            std::memcpy(&type, list.data() + at, sizeof(type));
            at += sizeof(u32);
            if (type >= actions_count || !sizes[type])
                return wrong(std::format("has the action {} of {} of no type the game knows ({})", k + 1, count, type));
            u32 size = sizes[type];
            Step step{Action(type), 0, nullptr};
            // An old colour lacks its two times of life: the list ends there, or the next action begins.
            if (type == TargetColor)
            {
                constexpr u32 times = 2 * sizeof(float);
                const size_t left = list.size() - at;
                const bool last = k + 1 == count;
                if (left == size - times || (left >= size && !last && !begins(list.subspan(at + size)) && begins(list.subspan(at + size - times))))
                {
                    size -= times;
                    step.lacks_times = true;
                }
            }
            if (list.size() - at < size)
                return wrong(std::format("has the action {} of {} (type {}) cut short: {} of its {} bytes", k + 1, count, type, list.size() - at, size));
            std::memcpy(&step.flags, list.data() + at, sizeof(u32));
            step.record = list.data() + at + 2 * sizeof(u32);
            steps.push_back(step);
            at += size;
        }
        return steps;
    }

    // What its particles play besides, when they are of a group.
    struct Children
    {
        std::string along, birth, death;
        bool again = false; // what goes along begins anew when it is over
    };

    void end_when(const std::string& condition, const Children& children)
    {
        line("    if {} {{", condition);
        if (!children.along.empty())
            line("        end(particle.carried)");
        if (!children.death.empty())
            line("        play(\"{}\", position = particle.position, velocity = (particle.position - particle.origin) / engine.dt)", children.death);
        line("        kill()");
        line("    }}");
    }

    void act(const Step& step, const Sprite& sprite, const Children& children, float& life)
    {
        Record r(step.record);
        const bool with_turn = (step.flags & turns) != 0;
        const std::string t = say(with_turn);
        const auto place = [&](const Fvector& p) { return std::format("classic_place({}, {})", say(p), t); };
        const auto way = [&](const Fvector& v) { return std::format("classic_way({}, {})", say(v), t); };
        // The three numbers most of the forces end with.
        const auto force = [&] {
            const std::string strength = r.number(), soft = r.number(), reach = say(std::min(r.take<float>(), 1e15f));
            return std::format("strength = {}, soft = {}, reach = {}", strength, soft, reach);
        };
        switch (step.action)
        {
        case Avoid:
        {
            const Domain d = r.take<Domain>();
            const std::string ahead = say(std::min(r.take<float>(), 1e15f)), strength = r.number(), soft = r.number();
            const std::string how = std::format("ahead = {}, strength = {}, soft = {}", ahead, strength, soft);
            if (d.shape == Shape::Plane)
                line("    classic_avoid_plane(point = {}, normal = {}, {})", place(d.p1), way(d.p2), how);
            else if (d.shape == Shape::Sphere)
                line("    classic_avoid_sphere(center = {}, outer = {}, {})", place(d.p1), say(d.outer), how);
            else if (d.shape == Shape::Triangle || d.shape == Shape::Rectangle || d.shape == Shape::Disc)
                line("    classic_avoid_flat(shape = {}, point = {}, normal = {}, u = {}, v = {}, outer = {}, inner = {}, {})",
                    d.shape == Shape::Triangle ? "triangle" : d.shape == Shape::Disc ? "disc" : "rectangle", place(d.p1), way(d.p2), way(d.u), way(d.v),
                    say(d.outer), say(d.inner), how);
            break;
        }
        case Bounce:
        {
            const Domain d = r.take<Domain>();
            const std::string keeps = r.number(), returns = r.number(), least2 = r.number();
            const std::string how = std::format("keeps = {}, returns = {}, least2 = {}", keeps, returns, least2);
            if (d.shape == Shape::Sphere)
                line("    classic_bounce_sphere(center = {}, outer = {}, inner = {}, {})", place(d.p1), say(d.outer), say(d.inner), how);
            else if (d.shape == Shape::Plane)
                line("    classic_bounce(shape = plane, point = {}, normal = {}, {})", place(d.p1), way(d.p2), how);
            else if (d.shape == Shape::Triangle || d.shape == Shape::Rectangle || d.shape == Shape::Disc)
                line("    classic_bounce(shape = {}, point = {}, normal = {}, u = {}, v = {}, outer = {}, inner = {}, {})",
                    d.shape == Shape::Triangle ? "triangle" : d.shape == Shape::Disc ? "disc" : "rectangle", place(d.p1), way(d.p2), way(d.u), way(d.v),
                    say(d.outer), say(d.inner), how);
            break;
        }
        case CopyVertex:
            if (r.take<u32>())
                line("    classic_mark()");
            break;
        case Damping:
        {
            const std::string keeps = r.vector(), low = r.number(), high = r.number();
            line("    classic_damp(keeps = {}, low2 = {}, high2 = {})", keeps, low, high);
            break;
        }
        case Explosion:
        {
            const Fvector center = r.take<Fvector>();
            const std::string speed = r.number(), strength = r.number(), width = r.number();
            r.take<float>();
            line("    classic_explosion(center = {}, speed = {}, strength = {}, width = {}, soft = {})", place(center), speed, strength, width, r.number());
            break;
        }
        case Gravity: line("    classic_gravity(pull = {})", r.vector()); break;
        case Jet:
        {
            const Fvector center = r.take<Fvector>();
            const Domain d = r.take<Domain>();
            line("    classic_jet(center = {}, way = {}, {})", place(center), turned(d, with_turn), force());
            break;
        }
        case KillOld:
        {
            life = r.take<float>();
            const bool young = r.take<u32>() != 0;
            end_when(std::format("particle.lived {} {}", young ? "<" : ">=", say(life)), children);
            break;
        }
        case Move: line("    classic_move(share = {})", say(sprite.wind)); break;
        case OrbitLine:
        {
            const Fvector point = r.take<Fvector>(), axis = r.take<Fvector>();
            line("    classic_orbit_line(point = {}, axis = {}, {})", place(point), way(axis), force());
            break;
        }
        case OrbitPoint: 
        {
            const Fvector center = r.take<Fvector>();
            line("    classic_orbit_point(center = {}, {})", place(center), force());
            break;
        }
        case RandomAccel: line("    classic_push(way = {})", turned(r.take<Domain>(), with_turn)); break;
        case RandomDisplace: line("    classic_shift(way = {})", turned(r.take<Domain>(), with_turn)); break;
        case RandomVelocity: line("    classic_throw(way = {})", turned(r.take<Domain>(), with_turn)); break;
        case Restore: line("    classic_restore(time = {})", r.number()); break;
        case Sink:
        case SinkVelocity:
        {
            const bool inside = r.take<u32>() != 0;
            const Domain d = r.take<Domain>();
            // A velocity is looked at as a place from the effect's own.
            const std::string within = is_in(d, step.action == Sink ? "particle.position" : "particle.velocity + classic_place((0, 0, 0), true)", with_turn);
            end_when(std::format("{}({})", inside ? "" : "!", within), children);
            break;
        }
        case SpeedLimit:
        {
            const std::string least = r.number();
            line("    classic_limit_speed(least = {}, most = {})", least, say(std::min(r.take<float>(), 1e15f)));
            break;
        }
        case TargetColor:
        {
            const std::string color = r.vector(), alpha = r.number(), scale = r.number();
            const float from = step.lacks_times ? 0 : r.take<float>(), to = step.lacks_times ? 1 : r.take<float>();
            line("    classic_target_color(color = {}, alpha = {}, scale = {}, from = {}, to = {})", color, alpha, scale, say(from * life), say(to * life));
            break;
        }
        case TargetSize:
        {
            const std::string size = r.vector();
            line("    classic_target_size(size = {}, scale = {})", size, r.vector());
            break;
        }
        case TargetRotate:
        case TargetRotateAgain:
        {
            const float target = _abs(r.take<Fvector>().x);
            line("    classic_target_rotation(target = {}, scale = {})", say(target), r.number());
            break;
        }
        case TargetVelocity:
        case TargetVelocityAgain:
        {
            const Fvector velocity = r.take<Fvector>();
            line("    classic_target_velocity(velocity = {}, scale = {})", way(velocity), r.number());
            break;
        }
        case Vortex:
        {
            const Fvector center = r.take<Fvector>(), axis = r.take<Fvector>();
            line("    classic_vortex(center = {}, axis = {}, {})", place(center), way(axis), force());
            break;
        }
        case Turbulence:
        {
            const float frequency = r.take<float>();
            const s32 octaves = std::clamp(r.take<s32>(), 0, 32);
            const float magnitude = r.take<float>(), reach = r.take<float>();
            const std::string offset = r.vector();
            // The slope was a difference over `reach`. Where that is little beside the finest cells, it is the slope itself.
            const bool is_wide = _abs(reach * frequency) * std::pow(2.059f, float(octaves - 1)) > 0.25f;
            if (is_wide)
                line("    classic_wide_turbulence(frequency = {}, magnitude = {}, way = {}, offset = {}, octaves = {})", say(frequency), say(magnitude), say(reach), offset, octaves);
            else
                line("    classic_turbulence(frequency = {}, strength = {}, offset = {}, octaves = {})", say(frequency), say(magnitude * reach), offset, octaves);
            break;
        }
        case Scatter:
        {
            const Fvector center = r.take<Fvector>();
            line("    classic_scatter(center = {}, {})", place(center), force());
            break;
        }
        default: break;
        }
    }

    void bear(const Step& step, const Sprite& sprite, const Children& children)
    {
        Record r(step.record);
        const bool with_turn = (step.flags & turns) != 0;
        const Domain position = r.take<Domain>(), velocity = r.take<Domain>(), rotation = r.take<Domain>(), size = r.take<Domain>(), color = r.take<Domain>();
        const std::string alpha = r.number();
        r.take<float>(); // the rate
        const float age = r.take<float>(), spread = r.take<float>();
        const Fvector parent = r.take<Fvector>();
        const float follows = r.take<float>();
        const std::string moved = m_local ? say(parent) : std::format("engine.velocity * {}", say(follows));
        line("    classic_born(position = {}, velocity = {} + {},", placed(position, with_turn), turned(velocity, with_turn), moved);
        line("        size = {}, rotation = {}.x,", step.flags & single_size ? std::format("classic_same({})", point_in(size)) : point_in(size),
            rotation.shape == Shape::Point ? std::format("vec3{}", point_in(rotation)) : point_in(rotation));
        line("        color = {}, alpha = {}, age = {})", point_in(color), alpha, spread != 0 ? std::format("{} + classic_normal() * {}", say(age), say(spread)) : say(age));
        if (sprite.has(Sprite::random_frame))
            line("    classic_first_frame(count = {})", std::max(sprite.frame_count, 1));
        if (sprite.has(Sprite::animated | Sprite::random_way))
            line("    classic_any_way()");
        line("    classic_step()");
        if (!children.birth.empty())
            line("    play(\"{}\", position = particle.position)", children.birth);
        if (!children.along.empty())
            line("    particle.carried = play(\"{}\", position = particle.position{})", children.along, children.again ? ", repeats = true" : "");
    }

    // What ends every step.
    void finish(const Sprite& sprite, const Children& children)
    {
        if (sprite.has(Sprite::framed | Sprite::animated))
            line("    classic_play(speed = {}, count = {})", say(sprite.frame_speed), std::max(sprite.frame_count, 1));
        if (!sprite.has(Sprite::collides))
            return;
        const bool deletes = sprite.has(Sprite::ends_at_walls);
        line("    classic_collide(objects = {}, deletes = {}, keeps = {}, returns = {}, least2 = {})", say(sprite.has(Sprite::hits_objects)), say(deletes),
            say(sprite.keeps), say(sprite.returns), say(sprite.least2));
        if (deletes)
            end_when("transient.struck", children);
    }

    static bool is_of_pairs(const Action action) { return action == Follow || action == Gravitate || action == MatchVelocity; }

    // ---------------------------------------------------------------------------------------------------- Emitters

    void begin_emitter(const u32 number, const u32 most, const std::string& time)
    {
        line("emitter e{} {{", number);
        line("most = {} ages = false interpolate = false motion = none space = {}", most, m_local ? "local" : "world");
        line("emitter.spawn {{ classic_begin() }}");
        line("emitter.update {{");
        line("    {}", time);
    }

    // Its cells are an effect of its own, for they are told how long the fire has burned already.
    void fire(const u32 number, const Sprite& sprite, const std::string& time)
    {
        begin_emitter(number, 1, time);
        line("    classic_one()");
        line("}}");
        if (const Fluid* const by = m_definitions.fluid(sprite.fluid); by->blast)
        {
            line("particle.spawn {{ classic_blast(fine = \"{0}{1}\", coarse = \"{0}{1}\\far\") }}", fires, sprite.fluid);
            line("particle.update {{ if particle.age > {} {{ kill() }} }}", say(by->duration()));
            line("}}");
            return;
        }
        line("particle.spawn {{ particle.fine = int(0) particle.coarse = int(0) particle.lived = 0 particle.took = 0 }}");
        line("particle.update {{ classic_fire(fine = \"{0}{1}\", coarse = \"{0}{1}\\far\") }}", fires, sprite.fluid);
        line("}}");
    }

    // The presets were written for cells that lost more of their heat and of their speed with every step than those of the
    // library do. The factors stand for that: a preset looks as it has always looked.
    std::string cells_of_fire(const Fluid& by, const bool is_far)
    {
        const FireBox& rules = *g_fire_box;
        const FireFactors& times = *g_fire_factors;
        const FirePlume& plume = *g_fire_plume;
        const float across = rules.cells[0], up = rules.cells[1];
        const float cell = by.number("fluid_cell") * (rules.preset_cells / across), base = by.number("fluid_base");
        const float given = by.number("fluid_radius"), radius = given > 0 ? given : by.number("radius") * rules.bed_of_radius;
        const Fvector box{across * cell, up * cell, across * cell}, middle{0, base - rules.below + box.y * 0.5f, 0};
        const float wide = std::max(rules.plume_wide, box.x * rules.plume_of_box), high = wide * rules.plume_high, less = is_far ? rules.far_coarser : 1.f;
        const auto size = [&](const float x, const float y) { return std::format("({}, {}, {})", int(x / less), int(y / less), int(x / less)); };
        m_text = "use \"library/fires.effect\"\neffect fire {\n";
        line("tick = {} warm = user.lived warm_tick = {} hidden = sleep unseen = {} distance = {}", say(rules.tick), say(rules.warm_tick), say(rules.unseen),
            say(rules.distance));
        line("user.lived = 0 user.hides = 0 user.within = 1000000");
        line("system.spawn {{");
        line("    fire_begins(goes_out = {}, smokes_on = {}, box = {}, middle = {}, edge = {}, lived = user.lived, hides = user.hides, {})", say(by.number("fluid_douse")),
            say(by.number("fluid_smoulder")), say(box), say(middle), say(cell * rules.edge),
            is_far ? std::string("nearest = user.within") : std::format("farthest = user.within * {}", say(rules.overlap)));
        line("}}");
        line("system.update {{ fire_goes() }}");
        line("emitter holds like fire_holds {{ }}");
        line("grid gas_far like fire_far {{ cells = {} extent = {} at = {} }}", size(across / 2, up / 2), say(box), say(middle));
        line("grid gas like fire {{");
        line("    cells = {} extent = {} at = {}", size(across, up), say(box), say(middle));
        line("    emitter.spawn {{");
        const auto tells = [&](const std::string_view name, const float value) { line("        emitter.{} = {}", name, say(value)); };
        tells("base", base);
        tells("radius", std::max(radius, rules.least_bed));
        tells("deep", by.number("fluid_bed"));
        tells("fuel_there", by.number("fluid_fuel"));
        tells("catches", by.number("fluid_couple") * times.catches);
        tells("blows", by.number("fluid_inject") * times.blows);
        tells("smoulders", by.number("fluid_smoulder_soot") * times.smoulders);
        tells("rise", by.number("fluid_buoyancy") * times.rise);
        tells("weigh", -by.number("fluid_smoke_lift"));
        tells("swirl", by.number("fluid_vorticity") * times.swirl);
        tells("smoke_fades", by.number("fluid_smoke_fade"));
        tells("heat_fades", by.number("fluid_cooling") * times.heat_fades);
        tells("heat_goes", by.number("fluid_cooling") * times.heat_goes);
        tells("burns", by.number("fluid_burn") * times.burns);
        tells("kindles", by.number("fluid_ignition"));
        tells("burning_heat", by.number("fluid_t_per_burn"));
        tells("burning_smoke", by.number("fluid_smoke_per_burn") * times.smoke);
        tells("burning_swells", by.number("fluid_expansion") * times.swells);
        line("    }}");
        const float absorbs = by.number("fluid_absorb"), detail = by.number("fluid_detail");
        line("    volume {{");
        line("        by = show_fire glows = {} power = {} hottest = {} absorbs = {} absorbs_hot = {} albedo = {}", say(by.number("fluid_flame") * times.glows),
            say(by.number("fluid_emission_pow") + times.power_more), say(by.number("fluid_core_t") * times.hottest), say(absorbs),
            say(by.number("fluid_absorb_hot")), say(by.number("fluid_albedo")));
        line("        detail = {} detail_size = {} detail_rise = {} brightest = {} warms = {} crisp = {} edges = {}", say(detail * times.detail / less),
            say(by.number("fluid_detail_size")), say(by.number("fluid_detail_rise")), say(by.number("fluid_ceiling") * times.brightest),
            say(by.number("fluid_ember")), say(times.crisp), int(times.edges / less));
        line("    }}");
        line("}}");
        line("grid plume like fire_plume {{");
        line("    cells = {} extent = {} at = {}", size(rules.plume_cells[0], rules.plume_cells[1]), say(Fvector{wide, high, wide}), say(Fvector{0, high * 0.5f - rules.plume_below, 0}));
        line("    volume {{ by = show_plume edges = {} detail = {} detail_size = {} detail_rise = {} lobe = {} absorbs = {} albedo = {} flame = {} }}", int(plume.edges / less),
            say(plume.detail / less), say(plume.detail_size), say(plume.detail_rise), say(plume.lobe), say(absorbs * plume.absorbs), say(by.number("fluid_albedo")),
            say(Fvector{0, base + plume.flame_over, 0}));
        line("}}");
        m_text += "}\n";
        return std::move(m_text);
    }

    std::string cells_of_blast(const Fluid& by, const bool is_far)
    {
        const BlastBox& rules = *g_blast_box;
        const BlastFactors& times = *g_blast_factors;
        const float across = rules.cells[0], up = rules.cells[1];
        const float cell = by.number("blast_cell"), lift = by.number("blast_lift");
        const float radius = by.number("blast_radius"), throws = by.number("blast_inject");
        const Fvector box{across * cell, up * cell, across * cell}, middle{0, lift - radius - rules.below + box.y * 0.5f, 0};
        const float less = is_far ? rules.far_coarser : 1.f;
        const auto size = [&](const float x, const float y) { return std::format("({}, {}, {})", int(x / less), int(y / less), int(x / less)); };
        m_text = "use \"library/fires.effect\"\neffect blast {\n";
        line("tick = {} hidden = play distance = {}", say(is_far ? rules.far_tick : rules.tick), say(rules.distance));
        line("system.spawn {{");
        line("    blast_begins(lasts = {}, fades = {}, throws = {}, swells = {}, swells_for = {}, sinks = {}, sinks_for = {})", say(by.duration()),
            say(by.number("blast_fade")), say(throws), say(by.number("blast_divergence") * times.swells),
            say(by.number("blast_divergence_tau")), say(by.number("blast_divergence_neg")),
            say(by.number("blast_divergence_neg_tau")));
        line("}}");
        line("system.update {{ blast_goes() }}");
        line("emitter holds like fire_holds {{ }}");
        line("grid gas_far like fire_far {{ cells = {} extent = {} at = {} }}", size(across / 2, up / 2), say(box), say(middle));
        line("grid gas like blast {{");
        line("    cells = {} extent = {} at = {}", size(across, up), say(box), say(middle));
        line("    emitter.spawn {{");
        const auto tells = [&](const std::string_view name, const float value) { line("        emitter.{} = {}", name, say(value)); };
        tells("base", lift);
        tells("radius", radius);
        tells("fuel_there", by.number("fluid_fuel"));
        tells("catches", by.number("fluid_couple"));
        tells("pilot", by.number("blast_pilot"));
        tells("throws", by.number("blast_speed") * times.speed);
        tells("ring", by.number("blast_ring"));
        tells("dust", by.number("blast_dust"));
        tells("rise", by.number("fluid_buoyancy") * times.rise);
        tells("weigh", -by.number("fluid_smoke_lift") * times.weigh);
        tells("churns", by.number("fluid_vorticity") * times.churns);
        tells("smoke_fades", by.number("fluid_smoke_fade"));
        tells("heat_fades", by.number("fluid_cooling") * times.heat_fades);
        tells("heat_goes", by.number("fluid_cooling") * times.heat_goes);
        tells("burns", by.number("fluid_burn"));
        tells("kindles", by.number("fluid_ignition"));
        tells("burning_heat", by.number("fluid_t_per_burn"));
        tells("burning_smoke", by.number("fluid_smoke_per_burn"));
        tells("burning_swells", by.number("fluid_expansion"));
        line("    }}");
        line("    stage feed {{ blast_throws() fire_wind(share = {}, at_ground = {}, sheltered = {}) }}", say(by.number("fluid_wind_relax")),
            say(by.number("blast_wind_floor")), say(cell * rules.sheltered));
        line("    volume {{");
        line("        by = show_fire blast = true glows = {} power = {} hottest = {} absorbs = {} absorbs_hot = {} albedo = {}", say(by.number("fluid_emission")),
            say(by.number("fluid_emission_pow")), say(by.number("fluid_core_t")),
            say(by.number("fluid_absorb") * by.number("fluid_smoke_gain")), say(by.number("fluid_absorb_hot")), say(by.number("fluid_albedo")));
        line("        brightest = {} crisp = {} edges = {} detail = {} detail_size = {} detail_rise = {}", say(rules.brightest), say(rules.crisp), int(by.number("fluid_edge_fade") / less),
            say(rules.detail / less), say(rules.detail_size), say(rules.detail_rise));
        line("    }}");
        line("}}");
        m_text += "}\n";
        return std::move(m_text);
    }

    void sprites(const u32 number, const Sprite& sprite, const Children& children, const std::string& time)
    {
        const std::vector<Step> steps = steps_of(sprite);
        begin_emitter(number, std::min(sprite.most, g_classic->most), time);
        if (sprite.wind > 0)
            line("    classic_air(share = {})", say(sprite.wind));
        u32 sources = 0;
        bool room_was_made = false;
        for (const Step& step : steps)
            if (step.action == KillOld || step.action == Sink || step.action == SinkVelocity)
                room_was_made = true;
            else if (step.action == Source)
            {
                float rate;
                std::memcpy(&rate, step.record + 5 * sizeof(Domain) + sizeof(float), sizeof(rate));
                line("    classic_rate(rate = {}, group = {}{})", say(rate), sources++, room_was_made ? "" : std::format(", room = {}", sprite.most));
            }
        line("}}");

        line("particle.spawn {{");
        line("    particle.backward = false particle.struck = false");
        u32 source = 0;
        for (size_t i = 0; i < steps.size(); ++i)
        {
            if (steps[i].action != Source)
                continue;
            if (sources > 1)
                line("    if spawn.group == {} {{", source);
            ++source;
            bear(steps[i], sprite, children);
            // It lives through the rest of the step it is born in.
            float life = 1;
            for (size_t k = 0; k < i; ++k)
                if (steps[k].action == KillOld)
                    life = Record(steps[k].record).take<float>();
            for (size_t k = i + 1; k < steps.size(); ++k)
                if (steps[k].action != Source && !is_of_pairs(steps[k].action))
                    act(steps[k], sprite, children, life);
            finish(sprite, children);
            if (sources > 1)
                line("    }}");
        }
        line("}}");

        line("particle.update {{");
        line("    classic_step()");
        line("    if emitter.gone {{ kill() }}");
        float life = 1;
        for (const Step& step : steps)
            if (step.action != Source && !is_of_pairs(step.action))
                act(step, sprite, children, life);
        finish(sprite, children);
        if (!children.along.empty())
            line("    carry(particle.carried, position = particle.position, velocity = (particle.position - particle.origin) / engine.dt)");
        line("}}");

        u32 stage = 0;
        for (const Step& step : steps)
            if (is_of_pairs(step.action))
            {
                Record r(step.record);
                const std::string strength = r.number(), soft = r.number();
                const float reach = r.take<float>();
                line("stage pairs{} (pairs = {}) {{ {}(strength = {}, soft = {}, reach = {}) }}", stage++, reach < 1e6f ? say(reach) : "0",
                    step.action == Follow ? "classic_follow" : step.action == Gravitate ? "classic_gravitate" : "classic_match", strength, soft,
                    say(std::min(reach, 1e15f)));
            }

        if (sprite.has(Sprite::drawn))
            look(sprite);
        line("}}");
    }

    void look(const Sprite& sprite)
    {
        const bool framed = sprite.has(Sprite::framed);
        const s32 count = std::max(sprite.frame_count, 1), columns = std::max(sprite.frame_columns, 1);
        const bool blends = framed && sprite.has(Sprite::animated) && count > 1;
        line("sprites {{");
        line("    by = classic_sprites sort = none");
        line("    shader = \"{}\" texture = \"{}\"", sprite.shader, sprite.texture);
        if (framed)
            line("    frames = ({}, {}, {}, {}) blended = {} count = {} blends = {}", columns, count, say(sprite.frame_size.x), say(sprite.frame_size.y), say(blends),
                count, say(blends));
        if (sprite.bends < 1)
            line("    bends = {}", say(sprite.bends));
        if (sprite.has(Sprite::culled))
            line("    cull = {}", sprite.has(Sprite::culled_from_front) ? "front" : "back");
        if (sprite.has(Sprite::velocity_scale))
            line("    velocity_scale = ({}, {})", say(sprite.scale.x), say(sprite.scale.y));
        if (sprite.has(Sprite::along_path))
        {
            line("    lies = along faces_way = {}", say(sprite.has(Sprite::faces_way)));
            if (sprite.has(Sprite::in_plane))
            {
                Fmatrix plane;
                plane.setXYZ(sprite.still);
                line("    in_plane = true still_up = {} still_right = {}", say(plane.k), say(plane.i));
            }
            else
                line("    still_up = {}", say(Fvector().setHP(-sprite.still.y, -sprite.still.x)));
        }
        line("}}");
    }

    void emitter(const u32 number, const Sprite& sprite, const Children& children, const std::string& of_group)
    {
        const Fluid* const by = sprite.fluid.empty() ? nullptr : m_definitions.fluid(sprite.fluid);
        const bool limited = by ? by->blast : sprite.has(Sprite::time_limit) && sprite.limit >= 0;
        const float limit = by ? by->duration() : sprite.limit;
        const std::string time = std::format("classic_time(limited = {}, limit = {}{})", say(limited), say(limited ? limit : 0.f), of_group);
        if (sprite.fluid == "off" || (!sprite.fluid.empty() && !by) || (sprite.fluid.empty() && !sprite.most))
        {
            begin_emitter(number, 1, time);
            line("}}");
            line("}}");
        }
        else if (by)
            fire(number, sprite, time);
        else
            sprites(number, sprite, children, time);
    }

public:
    Writer(const Definitions& definitions, const bool local, std::string& why) : m_definitions(definitions), m_local(local), m_why(why) {}

    std::string write(const std::string_view name)
    {
        if (name.starts_with(fires))
        {
            const std::string_view preset = name.substr(fires.size()), far = "\\far";
            const bool is_far = preset.ends_with(far);
            const Fluid* const by = m_definitions.fluid(is_far ? preset.substr(0, preset.size() - far.size()) : preset);
            return !by ? std::string() : by->blast ? cells_of_blast(*by, is_far) : cells_of_fire(*by, is_far);
        }
        const Sprite* const sprite = m_definitions.sprite(name);
        const Group* const group = sprite ? nullptr : m_definitions.group(name);
        if (!sprite && !group)
            return {};
        m_text = "use \"library/classic.effect\"\neffect classic {\n";
        line("tick = {}", say(g_classic->tick));
        if (sprite)
            emitter(0, *sprite, {}, {});
        else
        {
            u32 number = 0;
            for (const Group::Item& item : group->items)
            {
                const Sprite* const played = item.effect.empty() ? nullptr : m_definitions.sprite(item.effect);
                if (!played || m_definitions.is_left_out(item.effect))
                    continue;
                const auto child = [&](const std::string& effect) { return m_definitions.is_left_out(effect) ? std::string() : effect; };
                const Children children{child(item.along_with), child(item.at_birth), child(item.at_death), (item.flags & Group::Item::plays_again) != 0};
                emitter(number++, *played, children, std::format(", from = {}, till = {}, whole = {}, clears = {}", say(item.from), say(item.till),
                    say(group->limit), say(!(item.flags & Group::Item::stops_softly))));
            }
            // A group of nothing is over at once.
            if (!number)
                line("emitter e0 {{ most = 1 emitter.update {{ emitter.state = 1 }} }}");
        }
        m_text += "}\n";
        return std::move(m_text);
    }
};
} // namespace

std::string written(const Definitions& definitions, const std::string_view name, const bool local, std::string& why)
{
    return Writer(definitions, local, why).write(name);
}
} // namespace effects::classic
