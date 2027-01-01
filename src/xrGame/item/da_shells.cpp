// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "level/da_shells.h"

#include "object/Level.h"
#include "object/da_script_cam.h"
#include "object/loose_things.h"
#include "object/surface_trace.h"
#include "object/walkers.h"
#include "xrAssets/Lane.h"
#include "xrEngine/IRenderable.h"
#include "xrCDB/ISpatial.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "Include/xrRender/RenderVisual.h"
#include "object/GameObject.h"
#include "object/IPlayer.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/xr_object_list.h"
#include "object/entity_alive.h"
#include "xrCore/Tuning.h"

// Cases that may exist at once; the quality preset sets it (xrRender_sync_preset_derived).
extern int ps_shells_max;
extern float g_hud_mirror;

namespace da_shells
{
namespace
{
enum ESurface : u8
{
    surface_hard,
    surface_soft,
    surface_metal,
    surface_count
};

// What the section of a case may say.
struct CaseMake
{
    float radius, half_length, mass;
    Fvector2 speed, up, back, spin;

    void Read(const Tuning::Section& in)
    {
        in(radius, "radius");
        in(half_length, "half_length");
        in(mass, "mass");
        in(speed, "eject_speed");
        in(up, "eject_up");
        in(back, "eject_back");
        in(spin, "spin");
    }
};
const Tuning::Table<CaseMake> g_case_usual{"engine_spent_case"};

// What the section of them all may say.
struct CaseRules
{
    float render_distance, spawn_distance, sound_distance;
    float own_ignore_s;
    float gravity, drag;
    float kick_radius, kick_speed, kick_max, kick_mass;
    float sound_volume;
    float shadow_distance;
    u32 shadow_max;
    Fvector eject_dir; // right, up, forward of the weapon

    void Read(const Tuning::Section& in)
    {
        in(render_distance, "render_distance");
        in(spawn_distance, "spawn_distance");
        in(sound_distance, "sound_distance");
        in(own_ignore_s, "own_ignore_s");
        in(gravity, "gravity");
        in(drag, "drag");
        in(kick_radius, "kick_radius");
        in(kick_speed, "kick_speed");
        in(kick_max, "kick_max");
        in(kick_mass, "kick_mass");
        in(sound_volume, "sound_volume");
        in(shadow_distance, "shadow_distance");
        in(shadow_max, "shadow_max");
        in(eject_dir, "eject_dir");
    }
};
const Tuning::Table<CaseRules> g_cases_usual{"engine_spent_cases"};

struct CaseFlight
{
    float upward_share, wobble, off_wall;
    float longest_frame, steps_a_second;
    float spin_kept;
    Fvector2 spin_gained;
    float lost_below;

    void Read(const Tuning::Section& in)
    {
        in(upward_share, "upward_share");
        in(wobble, "wobble");
        in(off_wall, "off_wall");
        in(longest_frame, "longest_frame", 0.f, 1.f);
        in(steps_a_second, "steps_a_second", 1.f, 1000.f);
        in(spin_kept, "spin_kept");
        in(spin_gained, "spin_gained");
        in(lost_below, "lost_below");
    }
};
const Tuning::Table<CaseFlight> g_case_flight{"engine_spent_case_flight"};

struct CaseGround
{
    float floor_from, enters_under, falls_any_way;
    float most_speed, longest, rests_under;
    float thrown_back;
    float step_up, step_down;
    float woken_around;

    void Read(const Tuning::Section& in)
    {
        in(floor_from, "floor_from");
        in(enters_under, "enters_under");
        in(falls_any_way, "falls_any_way");
        in(most_speed, "most_speed");
        in(longest, "longest");
        in(rests_under, "rests_under");
        in(thrown_back, "thrown_back");
        in(step_up, "step_up");
        in(step_down, "step_down");
        in(woken_around, "woken_around");
    }
};
const Tuning::Table<CaseGround> g_case_ground{"engine_spent_case_ground"};

struct CaseKick
{
    float height, again_after, along_walk;
    Fvector2 upward;
    float highest_at;
    Fvector2 spin;

    void Read(const Tuning::Section& in)
    {
        in(height, "height");
        in(again_after, "again_after");
        in(along_walk, "along_walk");
        in(upward, "upward");
        in(highest_at, "highest_at");
        in(spin, "spin");
    }
};
const Tuning::Table<CaseKick> g_case_kick{"engine_spent_case_kick"};

struct CaseSurfaces
{
    xr_vector<xr_string> metal, soft; // parts of the names of their materials
    std::array<float, surface_count> bounce, rub, slide, roll;

    void Read(const Tuning::Section& in)
    {
        in(metal, "metal");
        in(soft, "soft");
        in(bounce, "bounce");
        in(rub, "rub");
        in(slide, "slide");
        in(roll, "roll");
    }
};
const Tuning::Table<CaseSurfaces> g_case_surfaces{"engine_spent_case_surfaces"};

struct CaseRing
{
    int most_variants, voices;
    float heard_from, loudest_at, quietest;
    Fvector2 pitch;
    float fades_from;

    void Read(const Tuning::Section& in)
    {
        in(most_variants, "most_variants", 0, 100);
        in(voices, "voices", 1, 16);
        in(heard_from, "heard_from");
        in(loudest_at, "loudest_at", 0.01f);
        in(quietest, "quietest", 0.f, 1.f);
        in(pitch, "pitch");
        in(fades_from, "fades_from");
    }
};
const Tuning::Table<CaseRing> g_case_ring{"engine_spent_case_ring"};

struct Casing : CaseMake
{
    shared_str section;
    shared_str visual_name;
    // The first instance: proves the model loads and stands in for the renderable's own visual. Every case has an
    // instance of its own besides - the renderer takes a visual into a pass once a frame, so cases sharing one drew
    // a single case. Instances of cases gone wait in the spare list.
    IRenderVisual* visual{};
    xr_vector<IRenderVisual*> spare;
    bool missing{};
    u32 sound_class{};
};

struct SoundClass
{
    shared_str name;
    // per surface: the variants, each with its own voices so one bounce does not cut another short
    xr_vector<ref_sound> voices[surface_count];
};

struct Config : CaseRules
{
    bool loaded{};
    bool enabled{};
    xr_vector<Casing> casings;
    xr_vector<std::pair<shared_str, u16>> by_particles;
    xr_vector<std::pair<shared_str, u16>> by_ammo; // prefix -> casing
    xr_vector<std::pair<shared_str, Fvector>> eject_by_weapon; // section prefix -> right/up/forward
    xr_vector<SoundClass> sounds;
};
Config cfg;

struct Shell
{
    Fvector pos{};
    Fvector vel{};
    Fvector spin{}; // world angular velocity, rad/s
    Fquaternion rot{};
    Fvector ground_n{0.f, 1.f, 0.f};
    float born{};
    float kicked{};
    float landed{};
    IRenderVisual* visual{};
    loose::Support support; // when it moves or goes, the case falls
    u16 casing{};
    u16 shooter{u16(-1)};
    u8 bounces{};
    u8 ground_surface{surface_hard};
    bool ground{}; // sliding or rolling on a surface
    bool resting{};
};
xr_vector<Shell> shells;

u32 kicks_total{};

float roll(const Fvector2& range) { return ::Random.randF(range.x, range.y); }

Fvector2 read_range(const CInifile& ini, pcstr section, pcstr key, Fvector2 fallback)
{
    if (!ini.line_exist(section, key))
        return fallback;
    return ini.r_fvector2(section, key);
}

ESurface surface_of(u16 material)
{
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(material);
    if (!mtl)
        return surface_hard;
    if (mtl->Flags.test(SGameMtl::flLiquid))
        return surface_soft;
    pcstr name = mtl->m_Name.c_str();
    const auto named_by = [name](const xr_vector<xr_string>& parts) {
        return std::ranges::any_of(parts, [name](const xr_string& part) -> bool { return strstr(name, part.c_str()); });
    };
    if (named_by(g_case_surfaces->metal))
        return surface_metal;
    return named_by(g_case_surfaces->soft) ? surface_soft : surface_hard;
}

void load()
{
    if (cfg.loaded)
        return;
    cfg.loaded = true;
    static_cast<CaseRules&>(cfg) = *g_cases_usual;
    string_path path;
    FS.update_path(path, "$game_config$", "dead_air_x64_shells.ltx");
    if (!FS.exist(path))
    {
        Msg("! [shells] dead_air_x64_shells.ltx not found - the sprite shells stay");
        return;
    }
    const CInifile ini(path, TRUE);
    constexpr pcstr main = "shells";
    if (!ini.section_exist(main))
        return;
    cfg.enabled = ini.line_exist(main, "enabled") ? ini.r_bool(main, "enabled") : true;
    const auto rf = [&](pcstr key, float& v) {
        if (ini.line_exist(main, key))
            v = ini.r_float(main, key);
    };
    rf("render_distance", cfg.render_distance);
    rf("spawn_distance", cfg.spawn_distance);
    rf("sound_distance", cfg.sound_distance);
    rf("own_ignore_s", cfg.own_ignore_s);
    rf("gravity", cfg.gravity);
    rf("drag", cfg.drag);
    rf("kick_radius", cfg.kick_radius);
    rf("kick_speed", cfg.kick_speed);
    rf("kick_max", cfg.kick_max);
    rf("kick_mass", cfg.kick_mass);
    rf("sound_volume", cfg.sound_volume);
    rf("shadow_distance", cfg.shadow_distance);
    if (ini.line_exist(main, "shadow_max"))
        cfg.shadow_max = ini.r_u32(main, "shadow_max");
    if (ini.line_exist(main, "eject_dir"))
        cfg.eject_dir = ini.r_fvector3(main, "eject_dir");

    // Sound classes first: a casing names one.
    if (ini.section_exist("shell_sounds"))
    {
        for (const auto& [name, prefix] : ini.r_section("shell_sounds").Data)
        {
            SoundClass& sc = cfg.sounds.emplace_back();
            sc.name = name;
            static constexpr pcstr surface_names[surface_count] = {"hard", "soft", "metal"};
            for (u32 s = 0; s < surface_count; ++s)
            {
                for (int variant = 1; variant <= g_case_ring->most_variants; ++variant)
                {
                    string_path file;
                    xr_sprintf(file, "%s%s_%d", prefix.c_str(), surface_names[s], variant);
                    if (!GEnv.Sound->exists(file))
                        break;
                    for (int voice = 0; voice < g_case_ring->voices; ++voice)
                        sc.voices[s].emplace_back().create(file, st_Effect, sg_SourceType);
                }
            }
        }
    }
    const auto sound_class = [&](pcstr name) -> u32 {
        for (u32 i = 0; i < cfg.sounds.size(); ++i)
            if (cfg.sounds[i].name == name)
                return i;
        return u32(-1);
    };

    const auto casing_index = [&](const shared_str& section) -> u16 {
        for (u16 i = 0; i < cfg.casings.size(); ++i)
            if (cfg.casings[i].section == section)
                return i;
        if (!ini.section_exist(section) || !ini.line_exist(section, "visual"))
        {
            Msg("! [shells] casing [%s] has no visual", section.c_str());
            return u16(-1);
        }
        Casing& c = cfg.casings.emplace_back();
        static_cast<CaseMake&>(c) = *g_case_usual;
        c.section = section;
        c.visual_name = ini.r_string(section, "visual");
        if (ini.line_exist(section, "radius"))
            c.radius = ini.r_float(section, "radius");
        if (ini.line_exist(section, "half_length"))
            c.half_length = ini.r_float(section, "half_length");
        if (ini.line_exist(section, "mass"))
            c.mass = ini.r_float(section, "mass");
        c.speed = read_range(ini, section.c_str(), "eject_speed", c.speed);
        c.up = read_range(ini, section.c_str(), "eject_up", c.up);
        c.back = read_range(ini, section.c_str(), "eject_back", c.back);
        c.spin = read_range(ini, section.c_str(), "spin", c.spin);
        c.sound_class = ini.line_exist(section, "sound") ? sound_class(ini.r_string(section, "sound")) : u32(-1);
        return u16(cfg.casings.size() - 1);
    };

    const auto read_map = [&](pcstr section, xr_vector<std::pair<shared_str, u16>>& out) {
        if (!ini.section_exist(section))
            return;
        for (const auto& [key, value] : ini.r_section(section).Data)
        {
            const u16 index = casing_index(value);
            if (index != u16(-1))
                out.emplace_back(key, index);
        }
    };
    read_map("shells_by_ammo", cfg.by_ammo);
    read_map("shells_by_particles", cfg.by_particles);
    // the longest prefix wins
    std::sort(cfg.by_ammo.begin(), cfg.by_ammo.end(),
        [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });

    if (ini.section_exist("shells_eject"))
    {
        for (const auto& [key, value] : ini.r_section("shells_eject").Data)
        {
            Fvector v{};
            scan(value.c_str(), v.x, ',', v.y, ',', v.z);
            cfg.eject_by_weapon.emplace_back(key, v);
        }
        std::sort(cfg.eject_by_weapon.begin(), cfg.eject_by_weapon.end(),
            [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
    }

    // The first shot of a weapon does not wait for its casing.
    for (const Casing& casing : cfg.casings)
        GEnv.Render->model_Announce(casing.visual_name.c_str(), {Assets::Priority::Prefetch});

    Msg("* [shells] %u casing(s), %u ammo and %u particle mapping(s), %u sound class(es)", u32(cfg.casings.size()),
        u32(cfg.by_ammo.size()), u32(cfg.by_particles.size()), u32(cfg.sounds.size()));
}

bool starts_with(const shared_str& s, const shared_str& prefix)
{
    return s.size() >= prefix.size() && 0 == strncmp(s.c_str(), prefix.c_str(), prefix.size());
}

u16 casing_for(const Ejection& shot)
{
    if (shot.ammo.size())
        for (const auto& [prefix, index] : cfg.by_ammo)
            if (starts_with(shot.ammo, prefix))
                return index;
    if (shot.particles.size())
        for (const auto& [name, index] : cfg.by_particles)
            if (name == shot.particles)
                return index;
    return u16(-1);
}

IRenderVisual* visual_of(Casing& c)
{
    if (c.visual || c.missing)
        return c.visual;
    string_path file;
    if (!FS.exist(file, "$game_meshes$", c.visual_name.c_str(), ".ogf"))
    {
        Msg("! [shells] model [%s] of casing [%s] not found - the sprite stays for it", c.visual_name.c_str(),
            c.section.c_str());
        c.missing = true;
        return nullptr;
    }
    c.visual = GEnv.Render->model_Create(c.visual_name.c_str());
    c.missing = !c.visual;
    return c.visual;
}

IRenderVisual* acquire(Casing& c)
{
    if (!c.spare.empty())
    {
        IRenderVisual* v = c.spare.back();
        c.spare.pop_back();
        return v;
    }
    return GEnv.Render->model_Create(c.visual_name.c_str());
}

void release(Shell& s)
{
    if (s.visual)
        cfg.casings[s.casing].spare.push_back(s.visual);
    s.visual = nullptr;
}

void remove_at(u32 index)
{
    release(shells[index]);
    shells[index] = shells.back();
    shells.pop_back();
}

// ---- the one renderable that draws every case ------------------------------------------------

class ShellsRenderable final : public SpatialBase, public RenderableBase
{
public:
    struct Item
    {
        IRenderVisual* visual;
        Fmatrix xform;
        float dist2;
    };
    // Written on the main thread in update, read by the render tasks of the frame that follows. Items go nearest
    // first; the shadow passes take the first shadow_count of them.
    xr_vector<Item> items[2];
    u32 shadow_count[2]{};
    std::atomic<u32> front{0};

    ShellsRenderable() : SpatialBase(g_pGamePersistent->SpatialSpace)
    {
        renderable.pROS_Allowed = true;
        renderable.visual = nullptr;
        renderable.xform.identity();
        spatial.type = 0;
    }
    ~ShellsRenderable() override
    {
        if (spatial.type)
            spatial_unregister();
        // the probe belongs to its casing: not for the base to delete
        renderable.visual = nullptr;
    }

    IRenderable* dcast_Renderable() override { return this; }

    void renderable_Parts(SceneParts& parts) override
    {
        const u32 index = front.load(std::memory_order_acquire);
        const auto& list = items[index];
        // Lights and cascades get only the nearest cases: farther off a centimetre of brass is below a shadow texel.
        for (u32 i = 0; i < list.size(); ++i)
            parts.add(*this, list[i].visual, list[i].xform, i < shadow_count[index] ? 0 : ScenePart::Unshadowed);
    }

    void place(const Fvector& center, float radius)
    {
        if (!spatial.type)
        {
            spatial.type = STYPE_RENDERABLE;
            spatial.sphere.set(center, radius);
            spatial_register();
            return;
        }
        if (!center.similar(spatial.sphere.P, 0.5f) || !fsimilar(radius, spatial.sphere.R))
        {
            spatial.sphere.set(center, radius);
            spatial_move();
        }
    }
};
ShellsRenderable* g_renderable{};

// ---- collision --------------------------------------------------------------------------------

// Bushes and the like let a case through, as they let the player.
bool trace(const Fvector& from, const Fvector& dir, float range, const IGameObject* ignore, SurfaceHit& hit)
{
    return trace_surface(SurfaceTrace::Thing, from, dir, range, ignore, hit);
}

// ---- sound ------------------------------------------------------------------------------------

void ring(const Shell& s, ESurface surface, float impact)
{
    const Casing& c = cfg.casings[s.casing];
    const CaseRing& heard = *g_case_ring;
    if (c.sound_class >= cfg.sounds.size() || impact < heard.heard_from)
        return;
    if (s.pos.distance_to_sqr(Device.vCameraPosition) > _sqr(cfg.sound_distance))
        return;
    auto& voices = cfg.sounds[c.sound_class].voices[surface];
    if (voices.empty())
        return;
    // a free voice from a random start, so a burst does not play one variant over and over
    const u32 count = u32(voices.size());
    const u32 start = u32(::Random.randI(int(count)));
    for (u32 i = 0; i < count; ++i)
    {
        ref_sound& v = voices[(start + i) % count];
        if (v._feedback())
            continue;
        v.play_at_pos(nullptr, s.pos, 0);
        v.set_volume(cfg.sound_volume * clampr(impact / heard.loudest_at, heard.quietest, 1.f));
        v.set_frequency(roll(heard.pitch));
        v.set_range(heard.fades_from, cfg.sound_distance);
        return;
    }
}

// ---- simulation -------------------------------------------------------------------------------

Fvector axis_of(const Shell& s)
{
    Fmatrix m;
    m.rotation(s.rot);
    return m.k;
}

// A world-space turn of the case. The rows of an Fmatrix are the basis and Fmatrix::rotation reads the
// quaternion the other way round, so the turn goes on the right, inverted.
void rotate(Shell& s, const Fvector& w, float dt)
{
    const float angle = w.magnitude() * dt;
    if (angle < EPS_S)
        return;
    Fvector axis;
    axis.div(w, angle / dt);
    Fquaternion dq;
    dq.rotation(axis, -angle);
    Fquaternion r;
    r.mul(s.rot, dq);
    s.rot = r;
    s.rot.normalize();
}

// Lay the case on its side on the surface, keeping its heading.
void lay_down(Shell& s, const Fvector& n)
{
    Fvector axis = axis_of(s);
    axis.mad(n, -axis.dotproduct(n));
    // standing on its end: falls over any way
    if (axis.square_magnitude() < g_case_ground->falls_any_way)
    {
        axis.random_dir();
        axis.mad(n, -axis.dotproduct(n));
    }
    axis.normalize_safe();
    Fmatrix m;
    m.identity();
    m.k = axis;
    m.j = n;
    m.i.crossproduct(m.j, m.k);
    s.rot.set(m);
    s.rot.normalize();
}

// What the case lies on from here: the surface for its friction, a body or a prop to watch.
void land_on(Shell& s, const SurfaceHit& hit)
{
    s.ground_n = hit.normal;
    s.ground_surface = surface_of(hit.material);
    s.support = {hit.object, hit.point};
}

void step_air(Shell& s, const Casing& c, float dt, float now)
{
    s.vel.y -= cfg.gravity * dt;
    s.vel.mul(1.f - cfg.drag * dt);
    Fvector move;
    move.mul(s.vel, dt);
    const float len = move.magnitude();
    rotate(s, s.spin, dt);
    if (len < EPS_S)
        return;
    Fvector dir;
    dir.div(move, len);
    IGameObject* ignore = (now - s.born < cfg.own_ignore_s) ? Level().Objects.net_Find(s.shooter) : nullptr;
    SurfaceHit hit;
    if (!trace(s.pos, dir, len + c.radius, ignore, hit))
    {
        s.pos.add(move);
        return;
    }
    s.pos.mad(dir, _max(hit.range - c.radius, 0.f));
    s.pos.mad(hit.normal, 0.001f);
    const float vn = s.vel.dotproduct(hit.normal);
    if (vn >= 0.f)
        return;
    Fvector v_n, v_t;
    v_n.mul(hit.normal, vn);
    v_t.sub(s.vel, v_n);
    // brass rings off stone and steel, thuds into earth
    const ESurface surface = surface_of(hit.material);
    v_t.mul(1.f - g_case_surfaces->rub[surface]);
    v_n.mul(-g_case_surfaces->bounce[surface]);
    s.vel.add(v_t, v_n);
    ++s.bounces;
    ring(s, surface, -vn);
    // a fresh tumble from the knock
    Fvector kick;
    kick.random_dir();
    s.spin.mul(g_case_flight->spin_kept);
    s.spin.mad(kick, -vn * roll(g_case_flight->spin_gained));
    // standing surface and the bounce all but gone: slide or roll from here on
    if (hit.normal.y > g_case_ground->floor_from && -vn < g_case_ground->enters_under)
    {
        s.ground = true;
        s.landed = now;
        land_on(s, hit);
        s.vel.mad(hit.normal, -s.vel.dotproduct(hit.normal));
        lay_down(s, hit.normal);
    }
}

void step_ground(Shell& s, const Casing& c, float dt, float now)
{
    const CaseGround& ground = *g_case_ground;
    const Fvector& n = s.ground_n;
    s.vel.mad(n, -s.vel.dotproduct(n));
    // a case on its side rolls across its axis and slides along it
    const Fvector axis = axis_of(s);
    float along = s.vel.dotproduct(axis);
    Fvector across;
    across.mad(s.vel, axis, -along);
    const auto damp = [&](float v, float decel) {
        const float m = _abs(v) - decel * dt;
        return m <= 0.f ? 0.f : (v > 0.f ? m : -m);
    };
    // Gravity along the surface against what the surface holds back: earth and grass keep a case on a slope it
    // rolls down on concrete. It slides along its axis and rolls across it, a thin tube with half the pull.
    Fvector slope;
    slope.set(0.f, -cfg.gravity, 0.f).mad(n, cfg.gravity * n.y);
    const float slope_along = slope.dotproduct(axis);
    Fvector slope_across;
    slope_across.mad(slope, axis, -slope_along);
    const float press = cfg.gravity * n.y;
    const float slide_drag = g_case_surfaces->slide[s.ground_surface] * press;
    const float roll_drag = g_case_surfaces->roll[s.ground_surface] * press;
    along = damp(along + slope_along * dt, slide_drag);
    across.mad(slope_across, 0.5f * dt);
    const float across_speed = across.magnitude();
    if (across_speed > EPS_S)
        across.mul(damp(across_speed, roll_drag) / across_speed);
    s.vel.mad(across, axis, along);

    float speed = s.vel.magnitude();
    if (speed > ground.most_speed)
    {
        s.vel.mul(ground.most_speed / speed);
        speed = ground.most_speed;
    }
    const bool holds = _abs(slope_along) <= slide_drag && 0.5f * slope_across.magnitude() <= roll_drag;
    if ((speed < ground.rests_under && holds) || now - s.landed > ground.longest)
    {
        s.vel.set(0.f, 0.f, 0.f);
        s.spin.set(0.f, 0.f, 0.f);
        s.resting = true;
        return;
    }
    // roll about the axis as fast as it travels across it
    Fvector roll_w;
    roll_w.crossproduct(n, across);
    roll_w.mul(1.f / _max(c.radius, 0.002f));
    rotate(s, roll_w, dt);

    Fvector next;
    next.mad(s.pos, s.vel, dt);
    // something in the way: knocked back
    SurfaceHit hit;
    const float travel = speed * dt;
    if (travel > EPS_S)
    {
        Fvector dir;
        dir.div(s.vel, speed);
        if (trace(s.pos, dir, travel + c.radius, nullptr, hit) && hit.normal.y < ground.floor_from)
        {
            const float vn = s.vel.dotproduct(hit.normal);
            s.vel.mad(hit.normal, -ground.thrown_back * vn);
            next = s.pos;
            ring(s, surface_of(hit.material), -vn);
        }
    }
    // stay on the ground, or fall off its edge
    Fvector probe = next;
    probe.mad(n, ground.step_up);
    const Fvector down{-n.x, -n.y, -n.z};
    if (trace(probe, down, ground.step_up + c.radius + ground.step_down, nullptr, hit) &&
        hit.normal.y > ground.floor_from)
    {
        s.pos.mad(probe, down, _max(hit.range - c.radius, 0.f));
        land_on(s, hit);
    }
    else
    {
        s.pos = next;
        s.ground = false;
    }
}

void step(Shell& s, float dt, float now)
{
    const Casing& c = cfg.casings[s.casing];
    if (s.ground)
        step_ground(s, c, dt, now);
    else
        step_air(s, c, dt, now);
    // nothing under it at all: gone
    if (s.pos.y < Level().ObjectSpace.GetBoundingVolume().vMin.y - g_case_flight->lost_below)
        s.born = -1.f;
}

// What it lay on is gone.
void fall(Shell& s)
{
    s.resting = false;
    s.ground = false;
    s.support = {};
}

// Feet on the move nudge the cases they walk through; a light case goes further than a heavy one,
// none takes off.
void kick(Shell& s, const Walker& w, float now)
{
    const CaseKick& given = *g_case_kick;
    const Fvector& feet_velocity = w.velocity;
    const Casing& c = cfg.casings[s.casing];
    const float walker_speed = feet_velocity.magnitude();
    Fvector away;
    away.sub(s.pos, w.position);
    away.y = 0.f;
    if (away.square_magnitude() < EPS_S)
        away.set(::Random.randF(-1.f, 1.f), 0.f, ::Random.randF(-1.f, 1.f));
    away.normalize_safe();
    away.mad(feet_velocity, given.along_walk / _max(walker_speed, EPS_S));
    away.y = 0.f;
    away.normalize_safe();
    const float speed = _min(walker_speed * cfg.kick_speed * _sqrt(cfg.kick_mass / _max(c.mass, 0.001f)), cfg.kick_max);
    s.vel.mul(away, speed);
    s.vel.y = roll(given.upward) * _min(speed, given.highest_at);
    Fvector spin;
    spin.random_dir();
    s.spin.mul(spin, speed * roll(given.spin));
    fall(s);
    s.kicked = now;
    s.bounces = 0;
    ++kicks_total;
}

u32 to_give_up()
{
    return loose::to_give_up(u32(shells.size()), [](u32 i) -> std::optional<loose::Lying> {
        const Shell& s = shells[i];
        return loose::Lying{s.resting, s.pos.distance_to_sqr(Device.vCameraPosition), s.born};
    });
}

} // namespace

bool eject(const Ejection& shot)
{
    load();
    if (!cfg.enabled || ps_shells_max <= 0 || !g_pGameLevel)
        return false;
    const u16 index = casing_for(shot);
    if (index == u16(-1))
        return false;
    Casing& c = cfg.casings[index];
    if (!visual_of(c))
        return false;

    // The hud weapon hangs where the arms would hold it, so its port is a world point already. Drawn with the
    // narrower hud field of view it shows farther out on screen; moved along the screen ray to match, the case
    // started most of a metre to the side, over the railing of a tower.
    Fvector origin = shot.position;
    if (origin.distance_to_sqr(Device.vCameraPosition) > _sqr(cfg.spawn_distance))
        return true;

    // The frame of the weapon: right, up and forward.
    Fvector forward = shot.forward;
    if (shot.hud)
        forward = Device.vCameraDirection;
    forward.normalize_safe();
    Fvector up{0.f, 1.f, 0.f}, right;
    right.crossproduct(up, forward);
    if (right.square_magnitude() < EPS_S)
        right = Device.vCameraRight;
    right.normalize();
    up.crossproduct(forward, right);

    if (shot.hud)
    {
        // out of the wall it is pressed against: not behind it
        Fvector dir;
        dir.sub(origin, Device.vCameraPosition);
        const float len = dir.magnitude();
        SurfaceHit hit;
        if (len > EPS_S && trace(Device.vCameraPosition, dir.div(len), len, Level().CurrentEntity(), hit))
            origin.mad(Device.vCameraPosition, dir, _max(hit.range - g_case_flight->off_wall, 0.f));
    }

    Fvector weights = cfg.eject_dir;
    for (const auto& [prefix, w] : cfg.eject_by_weapon)
    {
        if (starts_with(shot.weapon, prefix))
        {
            weights = w;
            break;
        }
    }
    // a mirrored hud weapon has its port on the other side
    if (shot.hud && g_hud_mirror < 0.f)
        weights.x = -weights.x;

    if (shells.size() >= u32(ps_shells_max))
        remove_at(to_give_up());

    IRenderVisual* instance = acquire(c);
    if (!instance)
        return false;
    Shell& s = shells.emplace_back();
    s.visual = instance;
    s.casing = index;
    s.shooter = shot.shooter ? shot.shooter->ID() : u16(-1);
    s.born = Device.fTimeGlobal;
    s.pos = origin;
    const float speed = roll(c.speed);
    Fvector dir;
    dir.mul(right, weights.x).mad(up, weights.y).mad(forward, weights.z);
    dir.normalize_safe();
    s.vel.mul(dir, speed);
    s.vel.mad(up, roll(c.up) * g_case_flight->upward_share);
    s.vel.mad(forward, roll(c.back));
    s.vel.add(shot.carrier_velocity);
    // The case leaves along the bore and tumbles end over end about the weapon's up axis.
    Fmatrix m;
    m.identity();
    m.k = forward;
    m.j = up;
    m.i = right;
    s.rot.set(m);
    s.spin.mul(up, roll(c.spin) * (::Random.randI(2) ? 1.f : -1.f));
    Fvector wobble;
    wobble.random_dir();
    s.spin.mad(wobble, roll(c.spin) * g_case_flight->wobble);
    return true;
}

void update()
{
    load();
    if (!cfg.enabled || shells.empty() || !g_pGameLevel)
    {
        if (g_renderable && !g_renderable->items[g_renderable->front.load()].empty())
        {
            const u32 back = g_renderable->front.load() ^ 1;
            g_renderable->items[back].clear();
            g_renderable->shadow_count[back] = 0;
            g_renderable->front.store(back, std::memory_order_release);
        }
        return;
    }
    // A preset lowered under the cases that are already lying about.
    while (shells.size() > u32(_max(ps_shells_max, 0)))
        remove_at(to_give_up());

    const float now = Device.fTimeGlobal;
    const float dt = _min(Device.fTimeDelta, g_case_flight->longest_frame);

    const std::span<const Walker> walkers = walkers_near();

    // Small steps: a case leaves the port at a few metres a second.
    const int substeps = iCeil(dt / (1.f / g_case_flight->steps_a_second));
    const float h = substeps ? dt / substeps : 0.f;
    for (Shell& s : shells)
    {
        // a case lying on a body or a prop falls when that moves or goes
        if (s.resting && s.support.gone())
            fall(s);
        if (!s.resting)
        {
            for (int i = 0; i < substeps && !s.resting && s.born >= 0.f; ++i)
                step(s, h, now);
        }
        if (s.born < 0.f || walkers.empty() || now - s.kicked < g_case_kick->again_after || !(s.resting || s.ground))
            continue;
        for (const Walker& w : walkers)
        {
            Fvector d;
            d.sub(s.pos, w.position);
            if (_abs(d.y) < g_case_kick->height && d.x * d.x + d.z * d.z < _sqr(cfg.kick_radius))
            {
                kick(s, w, now);
                break;
            }
        }
    }
    for (u32 i = 0; i < shells.size();)
    {
        if (shells[i].born < 0.f)
            remove_at(i);
        else
            ++i;
    }

    // What the camera sees this frame, near enough to be more than a pixel.
    if (!g_renderable)
        g_renderable = xr_new<ShellsRenderable>();
    const u32 back = g_renderable->front.load() ^ 1;
    auto& list = g_renderable->items[back];
    list.clear();
    // This frame's camera: the device puts its own full transform together only after the level's frame.
    Fmatrix full;
    full.mul(Device.mProject, Device.mView);
    CFrustum view;
    view.CreateFromMatrix(full, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
    const float far2 = _sqr(cfg.render_distance);
    for (const Shell& s : shells)
    {
        const float dist2 = s.pos.distance_to_sqr(Device.vCameraPosition);
        if (dist2 > far2)
            continue;
        const Casing& c = cfg.casings[s.casing];
        if (!view.testSphere_dirty(s.pos, c.half_length + c.radius))
            continue;
        auto& item = list.emplace_back();
        item.visual = s.visual;
        item.xform.mk_xform(s.rot, s.pos);
        item.dist2 = dist2;
    }
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.dist2 < b.dist2; });
    const float shadow2 = _sqr(cfg.shadow_distance);
    u32 shadowed = 0;
    while (shadowed < list.size() && shadowed < cfg.shadow_max && list[shadowed].dist2 < shadow2)
        ++shadowed;
    g_renderable->shadow_count[back] = shadowed;
    g_renderable->front.store(back, std::memory_order_release);
    // The main pass tests a renderable's own visual against the occluders before it asks for the leaves: one of the
    // cases, half a metre behind the eye - a box behind the near plane always passes, while one in front of it hid
    // every case with the camera against a wall.
    for (const Casing& c : cfg.casings)
    {
        if (c.visual)
        {
            g_renderable->renderable.visual = c.visual;
            break;
        }
    }
    g_renderable->renderable.xform.translate(Fvector().mad(Device.vCameraPosition, Device.vCameraDirection, -0.5f));
    if (g_renderable->renderable.visual)
        g_renderable->place(Device.vCameraPosition, cfg.render_distance);
}

void look(float height)
{
    if (shells.empty())
        return;
    Fvector centre{};
    for (const Shell& s : shells)
        centre.add(s.pos);
    centre.div(float(shells.size()));
    Fvector pos = centre;
    Fvector back = Device.vCameraDirection;
    back.y = 0.f;
    back.normalize_safe();
    pos.mad(back, -height * 0.7f);
    pos.y += height;
    Fvector dir;
    dir.sub(centre, pos).normalize();
    float h, p;
    dir.getHP(h, p);
    if (IPlayer* const player = the_player())
    {
        CDaScriptCamEffector* cam = player->script_cam_init();
        cam->m_position = pos;
        cam->m_hpb.set(h, p, 0.f);
    }
    Msg("* [shells] the camera looks at %.2f %.2f %.2f from %.2f %.2f %.2f", centre.x, centre.y, centre.z, pos.x, pos.y,
        pos.z);
}

void approach(float distance)
{
    IPlayer* const player = the_player();
    if (!player)
        return;
    const CEntityAlive& actor = player->body();
    Fvector centre{};
    u32 count = 0;
    for (const Shell& s : shells)
    {
        if (s.shooter == actor.ID())
        {
            centre.add(s.pos);
            ++count;
        }
    }
    if (!count)
        return;
    centre.div(float(count));
    Fvector dir;
    dir.sub(centre, actor.Position());
    dir.y = 0.f;
    if (dir.square_magnitude() < EPS_S)
        dir = Device.vCameraDirection;
    dir.y = 0.f;
    dir.normalize_safe();
    Fvector pos;
    pos.mad(centre, dir, -distance);
    pos.y = actor.Position().y;
    // MoveActor takes the heading and the pitch, not a direction
    float h, p;
    dir.getHP(h, p);
    player->MoveActor(pos, Fvector{p, h, 0.f});
    Msg("* [shells] the player stands %.1f m before the cases at %.2f %.2f %.2f", distance, centre.x, centre.y, centre.z);
}

void report()
{
    u32 flying = 0, ground = 0, resting = 0, own = 0;
    const u16 actor = the_player() ? the_player()->body().ID() : u16(-1);
    for (const Shell& s : shells)
    {
        (s.resting ? resting : (s.ground ? ground : flying))++;
        own += s.shooter == actor;
    }
    Msg("* [shells] %u case(s) of %d (%u the player's): %u flying, %u sliding, %u lying; %u drawn",
        u32(shells.size()), ps_shells_max, own, flying, ground, resting,
        g_renderable ? u32(g_renderable->items[g_renderable->front.load()].size()) : 0u);
    Msg("* [shells] %u kick(s) by feet so far", kicks_total);
    u32 shown = 0;
    for (const Shell& s : shells)
    {
        if (shown++ >= 10)
            break;
        const Fvector axis = axis_of(s);
        Msg("* [shells]   [%s] at %.2f %.2f %.2f, %.1f m from the camera, axis %.2f %.2f %.2f, %u bounce(s)%s",
            cfg.casings[s.casing].section.c_str(), s.pos.x, s.pos.y, s.pos.z, s.pos.distance_to(Device.vCameraPosition),
            axis.x, axis.y, axis.z, u32(s.bounces), s.resting ? ", lying" : (s.ground ? ", sliding" : ""));
    }
}

void ground_changed(const Fbox& box)
{
    Fbox near_it = box;
    near_it.grow(g_case_ground->woken_around);
    for (Shell& s : shells)
    {
        if (s.resting && near_it.contains(s.pos))
            fall(s);
    }
}

void forget()
{
    xr_delete(g_renderable);
    for (Shell& s : shells)
        release(s);
    shells.clear();
}

void level_unload()
{
    forget();
    for (Casing& c : cfg.casings)
    {
        for (IRenderVisual*& v : c.spare)
            GEnv.Render->model_Delete(v);
        c.spare.clear();
        if (c.visual)
            GEnv.Render->model_Delete(c.visual);
        c.visual = nullptr;
    }
    // The voices go now, while the sound engine is there: at exit they would outlive it. The next level reads the
    // config anew.
    cfg = Config{};
    kicks_total = 0;
}
} // namespace da_shells
