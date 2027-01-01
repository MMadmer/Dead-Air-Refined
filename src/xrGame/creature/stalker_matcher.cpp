// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"

#include "creature/stalker_matcher.h"

#include "creature/ai/stalker/ai_stalker.h"
#include "object/human_bones.h"
#include "creature/stalker_animation_manager.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrCore/Animation/PoseSearch.h"
#include "xrCore/Cpu.h"
#include "xrCore/Memory/Scratch.h"
#include "xrCore/Threading/ParallelFor.hpp"
#include "xrEngine/FrameShare.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <span>
#include <utility>

namespace
{
using pose_search::Ground;
using pose_search::Moment;
using pose_search::Table;
using Set = StalkerMatcher::Set;
constexpr size_t sets = size_t(Set::Count);

// The clips of a set by their names.
struct Names
{
    xr_vector<shared_str> loops, stands;
    // Which moments of the scenes are of the set, and whether any are, their feet tell and not their names.
    xr_vector<shared_str> scenes;
};
constexpr std::array<pcstr, sets> set_names{"", "calm_walk", "crouched_run"};

// configs\engine\motion_matching.ltx
struct MatchingData
{
    std::array<Names, sets> names;
    float least_material;                                                 // seconds
    u32 search_each, search_soon, not_again, lost_after, feet_lost_after; // ms
    float leapt_over;                                                     // metres
    float speed_known_from, speed_known_to;
    Fvector2 speed_brought; // times
    float looks_along, looks_along_within; // metres, radians

    void Read(const Tuning::Section& in)
    {
        for (size_t set = 1; set < sets; ++set)
        {
            const xr_string name = set_names[set];
            in(names[set].loops, (name + "_loops").c_str());
            in(names[set].stands, (name + "_stands").c_str());
            in(names[set].scenes, (name + "_scenes").c_str());
        }
        in(least_material, "least_material", EPS);
        in(search_each, "search_each");
        in(search_soon, "search_soon");
        in(not_again, "not_again");
        in(lost_after, "lost_after");
        in(feet_lost_after, "feet_lost_after");
        in(leapt_over, "leapt_over");
        in(speed_known_from, "speed_known_from", 0.f);
        in(speed_known_to, "speed_known_to");
        in(speed_brought, "speed_brought", EPS, type_max<float>);
        in(looks_along, "looks_along");
        in(looks_along_within, "looks_along_within");
        looks_along_within = deg2rad(looks_along_within);
    }
};
const Tuning::Table<MatchingData> g_matching{"engine_motion_matching"};

// Keys of a clip that are read at a time.
constexpr u32 piece_keys = 32;

// Seconds of all threads together a frame may take.
constexpr float searches_a_frame = 0.001f, readings_a_frame = 0.0005f;

// Seconds: the way ahead is gone over in such steps, as far as pose_search::g_way_ahead looks.
constexpr float step = 0.1f;
constexpr u32 steps = 10;

MotionID motion_of(const u32 value) { return {u16(value >> 16), u16(value)}; }

enum class Use : u8
{
    Main, // the loop that tells what the set is like
    Loop,
    Stand,
    Scene,
};

struct Taken
{
    Use use{};
    u32 frames{};
    pose_search::Clip clip;
};

struct Material
{
    xr_vector<Taken> taken; // until the table is made
    Table table;
    xr_vector<u32> travel; // the motions that are played in place
    float speed{}; // the body has in the clips
    float seconds{}; // of travelling
};
struct Materials
{
    std::array<Material, sets> of;
    std::atomic<bool> made{};
};

void make(Material& material)
{
    pose_search::Likeness like;
    for (const Taken& taken : material.taken)
    {
        if (taken.use == Use::Main)
            like.goes_by(taken.clip);
        else if (taken.use == Use::Stand)
            like.stands_by(taken.clip);
    }
    material.speed = like.speed;

    xr_vector<Moment> moments;
    const auto add = [&](const pose_search::Clip& clip, const pose_search::Stretch& stretch, const bool loops)
    {
        moments.clear();
        for (u32 key = stretch.from; key < stretch.to; ++key)
            moments.push_back(clip.moment(key, stretch.pace));
        material.table.add(clip.motion, stretch.from, loops, moments);
    };
    for (const auto& [use, frames, clip] : material.taken)
    {
        const u32 count = u32(clip.keys.size());
        if (!count || use == Use::Stand)
            continue;
        if (clip.measured.travels)
            material.travel.push_back(clip.motion);
        if (use != Use::Scene)
        {
            add(clip, {0, count, {}}, true);
            continue;
        }
        for (const pose_search::Stretch& stretch : pose_search::alike(clip, like))
        {
            add(clip, stretch, clip.measured.loops && stretch.to - stretch.from == count);
            material.seconds += float(stretch.to - stretch.from) * SAMPLE_SPF;
        }
    }
    material.table.settle();
    material.taken = {};
}

// The tables of one model, shared by all persons of it. Its clips are read in the pass, with the model of a living person;
// the tables are made of what was read by a job that needs nobody.
class Database
{
public:
    explicit Database(IKinematicsAnimated& skeleton);

    bool of(IKinematicsAnimated& skeleton) const;
    // Takes the next step towards the tables, once a frame. Whether there are pieces to read now.
    bool reads(IKinematicsAnimated& skeleton, u32 frame);
    size_t left() const { return m_pieces.size() - m_read; }
    // The one after so many of those left. By jobs.
    void read(size_t piece, IKinematicsAnimated& skeleton);
    void was_read(size_t pieces);

    const pose_search::Bones& bones() const { return m_bones; }
    // Null: the model has no clips for the set, or they are not looked through yet.
    const Material* clips_of(Set set) const;

private:
    struct Piece
    {
        pose_search::Clip* clip;
        u32 first;
    };

    // What the model is known by; the sets of motions stay for as long as it is.
    const CPartition* m_rig;
    u16 m_bone_count;
    xr_vector<shared_motions> m_motions;

    std::shared_ptr<Materials> m_materials{std::make_shared<Materials>()};
    pose_search::Bones m_bones;
    xr_vector<Piece> m_pieces;
    size_t m_read{};
    u32 m_asked{u32(-1)}; // the frame of the last step
    bool m_measured{}, m_given{};

    bool measured(IKinematicsAnimated& skeleton) const;
    void lay_out(IKinematicsAnimated& skeleton);
};

Database::Database(IKinematicsAnimated& skeleton)
    : m_rig(&skeleton.partitions()), m_bone_count(skeleton.dcast_PKinematics()->LL_BoneCount())
{
    for (u16 slot = 0; slot < skeleton.LL_MotionsSlotCount(); ++slot)
        m_motions.push_back(skeleton.LL_MotionsSlot(slot));

    const auto listed = [](const size_t set, const pcstr kind, const xr_vector<shared_str>& usual)
    {
        const xr_string key = xr_string(set_names[set]) + kind;
        if (!pSettings->line_exist("motion_matching", key.c_str()))
            return usual;
        xr_vector<shared_str> list;
        _SequenceToList(list, pSettings->r_string("motion_matching", key.c_str()));
        return list;
    };

    for (size_t set = 1; set < sets; ++set)
    {
        const Names& names = g_matching->names[set];
        Material& material = m_materials->of[set];
        u16 part = BI_NONE;
        const auto take = [&](const MotionID& motion, const Use use)
        {
            const CMotionDef& def = *skeleton.LL_GetMotionDef(motion);
            const u32 frames = skeleton.LL_MotionFrames(motion);
            if (def.Speed() < 0.01f || frames < 2)
                return;
            if (use == Use::Main)
                part = def.bone_or_part;
            else if (use == Use::Scene && def.bone_or_part != BI_NONE && def.bone_or_part != part)
                return;
            Taken& taken = material.taken.emplace_back();
            taken.use = use;
            taken.frames = frames;
            taken.clip.motion = motion.val();
            taken.clip.authored = def.Speed();
        };
        const auto take_named = [&](const xr_vector<shared_str>& list, const Use first, const Use other)
        {
            for (size_t i = 0; i < list.size(); ++i)
                if (const MotionID motion = skeleton.ID_Cycle_Safe(list[i]))
                    take(motion, i ? other : first);
        };

        take_named(listed(set, "_loops", names.loops), Use::Main, Use::Loop);
        if (material.taken.empty() || material.taken.front().use != Use::Main)
        {
            material.taken.clear();
            continue;
        }
        take_named(listed(set, "_stands", names.stands), Use::Stand, Use::Stand);
        for (const shared_str& begins : listed(set, "_scenes", names.scenes))
        {
            for (u16 slot = 0; slot < u16(m_motions.size()); ++slot)
            {
                const accel_map& cycles = *m_motions[slot].cycle();
                for (auto cycle = cycles.lower_bound(begins);
                    cycle != cycles.end() && !std::strncmp(cycle->first.c_str(), begins.c_str(), begins.size()); ++cycle)
                {
                    // Of a name that several sets have the last one is played.
                    const MotionID motion(slot, cycle->second);
                    if (skeleton.ID_Cycle_Safe(cycle->first) == motion)
                        take(motion, Use::Scene);
                }
            }
        }
    }
}

bool Database::of(IKinematicsAnimated& skeleton) const
{
    if (&skeleton.partitions() != m_rig || skeleton.LL_MotionsSlotCount() != m_motions.size() ||
        skeleton.dcast_PKinematics()->LL_BoneCount() != m_bone_count)
    {
        return false;
    }
    for (u16 slot = 0; slot < u16(m_motions.size()); ++slot)
        if (!(skeleton.LL_MotionsSlot(slot) == m_motions[slot]))
            return false;
    return true;
}

bool Database::measured(IKinematicsAnimated& skeleton) const
{
    const gait::Legs* const legs = skeleton.LL_Legs();
    if (!legs || legs->legs.size() < 2)
        return false;
    // All of them are asked for at once: the first question is what starts the measuring.
    bool all = true;
    for (const Material& material : m_materials->of)
        for (const Taken& taken : material.taken)
            if (taken.use != Use::Stand && !skeleton.LL_Gait(motion_of(taken.clip.motion)))
                all = false;
    return all;
}

void Database::lay_out(IKinematicsAnimated& skeleton)
{
    const gait::Legs& legs = *skeleton.LL_Legs();
    IKinematics& bones = *skeleton.dcast_PKinematics();
    m_bones.pelvis = legs.pelvis;
    for (u32 side = 0; side < 2; ++side)
    {
        m_bones.thighs[side] = legs.legs[side].thigh;
        m_bones.feet[side] = legs.legs[side].foot;
    }
    m_bones.hands = {bones.LL_BoneID(g_human_bones->left_hand), bones.LL_BoneID(g_human_bones->right_hand)};
    if (std::max({m_bones.pelvis, m_bones.thighs[0], m_bones.thighs[1], m_bones.feet[0], m_bones.feet[1]}) >= m_bone_count)
        return;

    for (Material& material : m_materials->of)
    {
        for (Taken& taken : material.taken)
        {
            pose_search::Clip& clip = taken.clip;
            if (taken.use != Use::Stand)
                clip.measured = *skeleton.LL_Gait(motion_of(clip.motion));
            const bool loop = clip.measured.kind == gait::Kind::Loop;
            // Without the loop everybody knows there is nothing to tell the scenes by.
            if (taken.use == Use::Main && !loop)
                break;
            if (taken.use == Use::Loop ? !loop : taken.use == Use::Scene && !(clip.measured.known() && clip.measured.travels))
                continue;
            // The last key of a loop is its first one.
            clip.keys.resize(clip.measured.loops ? taken.frames - 1 : taken.frames);
            for (u32 first = 0; first < clip.keys.size(); first += piece_keys)
                m_pieces.push_back({&clip, first});
        }
    }
}

bool Database::reads(IKinematicsAnimated& skeleton, const u32 frame)
{
    if (m_given || m_asked == frame)
        return false;
    m_asked = frame;
    if (!m_measured)
    {
        if (!measured(skeleton))
            return false;
        m_measured = true;
        lay_out(skeleton);
        if (m_pieces.empty())
            was_read(0);
    }
    return left() != 0;
}

void Database::read(const size_t piece, IKinematicsAnimated& skeleton)
{
    const auto [clip, first] = m_pieces[m_read + piece];
    const MotionID motion = motion_of(clip->motion);
    const ScratchScope scratch;
    const std::span<Fmatrix> places(
        static_cast<Fmatrix*>(scratch.take(m_bone_count * sizeof(Fmatrix), alignof(Fmatrix))), m_bone_count);

    for (u32 key = first; key < std::min(first + piece_keys, u32(clip->keys.size())); ++key)
    {
        const float seconds = float(key) * SAMPLE_SPF;
        Ground body;
        if (clip->measured.travels)
        {
            const gait::Way way = clip->measured.way_at(seconds);
            body = {way.place.x, way.place.z, way.heading};
        }
        skeleton.LL_MotionPose(motion, seconds, places);
        clip->keys[key] = pose_search::look(m_bones, places, body);
    }
}

void Database::was_read(const size_t pieces)
{
    m_read += pieces;
    if (m_read < m_pieces.size())
        return;
    m_given = true;
    m_pieces = {};
    m_read = 0;
    TaskScheduler->AddJob(JobPriority::Normal, "motion matching: tables", [materials = m_materials]
    {
        for (Material& material : materials->of)
            make(material);
        materials->made.store(true, std::memory_order_release);
    });
}

const Material* Database::clips_of(const Set set) const
{
    if (!m_materials->made.load(std::memory_order_acquire))
        return nullptr;
    const Material& material = m_materials->of[size_t(set)];
    return material.seconds >= g_matching->least_material ? &material : nullptr;
}

// The last third of a second and a little more, no two moments nearer than the tables tell apart.
template <typename T>
class Recent
{
    static constexpr u32 room = 16, apart = 20;

    std::array<T, room> m_items{};
    u32 m_count{};

public:
    static constexpr u32 most = room;

    void clear() { m_count = 0; }
    void add(const T& item)
    {
        if (!m_count || item.time - newest()->time >= apart)
            m_items[m_count++ % room] = item;
    }
    const T* newest() const { return m_count ? &m_items[(m_count - 1) % room] : nullptr; }
    std::span<const T> all() const { return {m_items.data(), std::min(m_count, room)}; }
};
struct Been
{
    u32 time;
    Fvector place;
    float heading;
};
struct Played
{
    u32 time;
    u32 row;
};
} // namespace

// Of the thread of the game; the jobs of the pass read it while that one waits for them.
struct StalkerMatcher::Memory
{
    explicit Memory(CAI_Stalker& person) : stalker(person) {}

    CAI_Stalker& stalker;
    IKinematicsAnimated* skeleton{};
    std::shared_ptr<Database> database;

    Request request;
    bool asks{};

    // What was seen since the set is asked for.
    Set followed{Set::None};
    Recent<Been> been;
    Recent<Played> played;
    std::array<Fvector, 2> feet{};
    u32 feet_seen_at{};
    bool feet_seen{};
    float most_speed{}; // of the way ahead, the last that was told

    bool searched{};
    u32 searched_at{}, serial{};
    bool waits{};
    u32 waits_since{};

    void begin_anew(const Set set)
    {
        followed = set;
        been.clear();
        played.clear();
        feet_seen = searched = waits = false;
        most_speed = 0.f;
    }
};

class Matches
{
public:
    using Person = StalkerMatcher::Memory;

    static Matches& all()
    {
        static Matches matches;
        return matches;
    }

    void join(Person& person) { m_people.push_back(&person); }
    void leave(const Person& person);
    void model(Person& person, IKinematicsAnimated* skeleton);
    void run();

private:
    struct Search
    {
        Person* person;
        const IKinematicsAnimated* skeleton;
        const Material* material;
        u32 since; // it is due
        bool changed;
        u32 going; // the row that is shown
        // Where nothing of the table is shown, what is.
        std::array<Fvector, 2> feet, feet_go;
        std::array<float, 2> hands;

        bool found;
        StalkerMatcher::Choice choice;
    };

    xr_vector<Person*> m_people;
    xr_vector<std::weak_ptr<Database>> m_databases;
    xr_vector<Search> m_searches;
    FrameShare m_searching{searches_a_frame}, m_reading{readings_a_frame};
    u32 m_ran_at{};

    std::shared_ptr<Database> of_model(IKinematicsAnimated& skeleton);
    bool there(Person& person);
    static bool on_his_own(const Person& person);
    void prepare(Person& person, u32 now);
    static void ask_way(const Person& person, u32 now, float scale, Moment& wanted);
    static void answer(Search& search, u32 now);
    void search_all(u32 now);
    void start_found(u32 now);
    void read_clips(Database& database, IKinematicsAnimated& skeleton);
};

void Matches::leave(const Person& person)
{
    std::erase(m_people, &person);
    for (Search& search : m_searches)
        if (search.person == &person)
            search.person = nullptr;
}

std::shared_ptr<Database> Matches::of_model(IKinematicsAnimated& skeleton)
{
    std::erase_if(m_databases, [](const std::weak_ptr<Database>& known) { return known.expired(); });
    for (const std::weak_ptr<Database>& known : m_databases)
        if (std::shared_ptr<Database> database = known.lock(); database && database->of(skeleton))
            return database;
    std::shared_ptr<Database> database = std::make_shared<Database>(skeleton);
    m_databases.push_back(database);
    return database;
}

void Matches::model(Person& person, IKinematicsAnimated* const skeleton)
{
    person.begin_anew(Set::None);
    person.asks = false;
    person.skeleton = skeleton;
    // The old one goes first: with the last person of a model its tables go, and another model may lie where it lay.
    person.database.reset();
    if (skeleton)
        person.database = of_model(*skeleton);
}

// Whether the person is in the world and alive, with the model his clips were found in. Of another one they are found anew.
bool Matches::there(Person& person)
{
    const CAI_Stalker& stalker = person.stalker;
    if (stalker.getDestroy() || !stalker.g_Alive())
        return false;
    IRenderVisual* const visual = stalker.Visual();
    IKinematicsAnimated* const shown = visual ? visual->dcast_PKinematicsAnimated() : nullptr;
    if (shown == person.skeleton && (!shown || person.database->of(*shown)))
        return shown;
    model(person, shown);
    return false;
}

// Whether nothing has his legs: no script, no clip of the whole body, no motion that carries it, no seat.
bool Matches::on_his_own(const Person& person)
{
    CStalkerAnimationManager& animation = person.stalker.animation();
    return !person.stalker.body_carried() && animation.script_animations().empty() && !animation.global().animation();
}

void Matches::prepare(Person& person, const u32 now)
{
    const StalkerMatcher::Request& request = person.request;
    const Material* const material = person.database->clips_of(request.set);
    if (!material)
        return;
    if (person.followed != request.set)
        person.begin_anew(request.set);

    if (const Been* const last = person.been.newest();
        last && (now - last->time > g_matching->lost_after ||
                    last->place.distance_to_xz(request.place) > g_matching->leapt_over))
    {
        person.been.clear();
    }
    person.been.add({now, request.place, request.heading});
    float most_speed = 0.f;
    for (u32 i = 0; i + 1 < request.ahead.count; ++i)
        most_speed = std::max(most_speed, request.ahead.points[i].most_speed);
    if (most_speed > g_matching->speed_known_from && most_speed < g_matching->speed_known_to)
        person.most_speed = most_speed;

    Search search{.person = &person, .skeleton = person.skeleton, .material = material, .going = Table::nobody};
    if (const BlendRef& blend = person.stalker.animation().legs().blend())
        search.going = material->table.row_of(blend->motionID.val(), blend->timeCurrent);
    if (search.going != Table::nobody)
        person.played.add({now, search.going});

    // The feet as they were shown last, and how far they have come since the time before.
    const IKinematics& shown = *person.skeleton->dcast_PKinematics();
    const pose_search::Bones& bones = person.database->bones();
    const u32 passed = now - person.feet_seen_at;
    const float by = passed && passed <= g_matching->feet_lost_after ? 1000.f / float(passed) : 0.f;
    for (u32 side = 0; side < 2; ++side)
    {
        search.feet[side] = shown.LL_GetTransform(bones.feet[side]).c;
        search.feet_go[side].sub(search.feet[side], person.feet[side]).mul(by);
        search.hands[side] = bones.hands[side] != BI_NONE ?
            shown.LL_GetTransform(bones.hands[side]).c.y - shown.LL_GetTransform(bones.pelvis).c.y : 0.f;
    }
    person.feet = search.feet;
    person.feet_seen_at = now;
    // How they go cannot be seen in one frame.
    if (!std::exchange(person.feet_seen, true) && search.going == Table::nobody)
        return;

    search.changed = !person.searched || request.serial != person.serial;
    const bool ends = search.going == Table::nobody || material->table.runs_out(search.going);
    if (!search.changed && now - person.searched_at < (ends ? g_matching->search_soon : g_matching->search_each))
        return;
    if (!std::exchange(person.waits, true))
        person.waits_since = now;
    search.since = person.waits_since;
    m_searches.push_back(search);
}

// Where the body will be and where it was, in its own space.
void Matches::ask_way(const Person& person, const u32 now, const float scale, Moment& wanted)
{
    const StalkerMatcher::Request& request = person.request;
    const way::Ahead& ahead = request.ahead;
    const auto seen = [&](const Fvector& gone, const float turned)
    {
        Ground place = pose_search::step_between({0.f, 0.f, request.heading}, {gone.x * scale, gone.z * scale, request.heading});
        place.heading = turned;
        return place;
    };
    const auto goes_to = [&](const float along)
    {
        const Fvector direction = way::direction_at(ahead, along);
        return direction.x != 0.f || direction.z != 0.f ? std::atan2(direction.x, direction.z) : request.wanted_heading;
    };

    way::State state = request.state;
    const bool led = ahead.count > 1;
    const Fvector from = led ? way::place_at(ahead, state.along) : request.place;
    // One that looks where he goes turns with the way; the wanted heading is of this moment only.
    const auto off_way = [&](const float along) { return angle_difference(request.wanted_heading, goes_to(along)); };
    const bool faces_way = led &&
        std::min(off_way(state.along), off_way(state.along + g_matching->looks_along)) < g_matching->looks_along_within;
    std::array<Ground, steps + 1> places{};
    float turned = 0.f, beyond = 0.f;
    for (u32 i = 1; i <= steps; ++i)
    {
        Fvector gone;
        if (led)
        {
            const float before = state.along;
            state = way::advance(ahead, state, request.pull, step);
            // Only a piece of the way is told: one that does not end there goes on as it went last.
            if (!ahead.ends && state.along >= ahead.length())
                beyond += std::max(state.speed * step - (state.along - before), 0.f);
            gone.sub(way::place_at(ahead, state.along), from).mad(way::direction_at(ahead, state.along), beyond);
        }
        else
            gone.mul(request.velocity, float(i) * step);
        const float goal = faces_way ? goes_to(state.along) : request.wanted_heading;
        turned += clampr(angle_normalize_signed(goal - request.heading - turned), -request.turns * step, request.turns * step);
        places[i] = seen(gone, turned);
    }

    for (size_t i = 0; i < pose_search::way_count; ++i)
    {
        const float when = pose_search::g_way_ahead->times[i];
        if (when > 0.f)
        {
            wanted.way[i] = places[u32(when / step + 0.5f)];
            continue;
        }

        const float back = -1000.f * when;
        const Been* nearest = nullptr;
        const auto off = [&](const Been& been) { return _abs(float(now - been.time) - back); };
        for (const Been& been : person.been.all())
            if (off(been) < (nearest ? off(*nearest) : back * 0.5f))
                nearest = &been;
        Fvector gone;
        if (nearest)
        {
            const float by = back / float(now - nearest->time);
            gone.sub(nearest->place, request.place).mul(by);
            wanted.way[i] = seen(gone, angle_normalize_signed(nearest->heading - request.heading) * by);
        }
        else
            wanted.way[i] = seen(gone.mul(request.velocity, when), 0.f);
    }
}

void Matches::answer(Search& search, const u32 now)
{
    const Person& person = *search.person;
    const StalkerMatcher::Request& request = person.request;
    const Table& table = search.material->table;

    // The clips go at a speed of their own and are brought to that of the body when they play: here it is the other way round.
    const Fvector2& bounds = g_matching->speed_brought;
    const float scale =
        person.most_speed > 0.f ? clampr(search.material->speed / person.most_speed, bounds.x, bounds.y) : 1.f;
    Table::Question question{.going = search.going, .changed = search.changed};
    ask_way(person, now, scale, question.wanted);
    const Ground goes = pose_search::step_between(
        {0.f, 0.f, request.heading}, {request.velocity.x * scale, request.velocity.z * scale, request.heading});
    question.wanted.goes_right = goes.x;
    question.wanted.goes_ahead = goes.z;
    question.wanted.feet = search.feet;
    question.wanted.feet_go = search.feet_go;
    question.wanted.hands = search.hands;
    if (search.going != Table::nobody)
    {
        const Moment shown = table.moment_of(search.going);
        question.wanted.feet = shown.feet;
        question.wanted.feet_go = shown.feet_go;
    }

    std::array<u32, Recent<Played>::most> rows;
    u32 count = 0;
    for (const Played& played : person.played.all())
        if (now - played.time <= g_matching->not_again)
            rows[count++] = played.row;
    question.played = {rows.data(), count};

    const u32 row = table.search(question).row;
    search.found = row != Table::nobody && row != search.going;
    if (!search.found)
        return;
    const Table::Place place = table.place_of(row);
    const xr_vector<u32>& travel = search.material->travel;
    search.choice = {motion_of(place.motion), place.seconds, std::ranges::find(travel, place.motion) != travel.end()};
}

void Matches::search_all(const u32 now)
{
    std::ranges::sort(m_searches, {}, &Search::since);
    // Who is left out asks again in the next frame, and is before those who come later.
    m_searches.erase(m_searches.begin() + m_searching.of(m_searches.size()), m_searches.end());

    std::atomic<u64> spent{};
    xr_parallel_for("motion matching", TaskRange<size_t>(0, m_searches.size()), [&](const TaskRange<size_t>& part)
    {
        const u64 begun = CPU::QPC();
        for (size_t i = part.begin(); i < part.end(); ++i)
            answer(m_searches[i], now);
        spent.fetch_add(CPU::QPC() - begun, std::memory_order_relaxed);
    });
    m_searching.took(float(double(spent.load()) / double(CPU::qpc_freq)), m_searches.size());
}

// A clip that is started tells the end of the one before it, and whoever hears of it may do anything: what was found for the
// others is looked at again when their turn comes.
void Matches::start_found(const u32 now)
{
    for (size_t i = 0; i < m_searches.size(); ++i)
    {
        const Search found = m_searches[i];
        if (!found.person)
            continue;
        Person& person = *found.person;
        person.searched = true;
        person.searched_at = now;
        person.serial = person.request.serial;
        person.waits = false;
        if (found.found && there(person) && person.skeleton == found.skeleton && on_his_own(person))
            person.stalker.animation().take_match(found.choice);
    }
    m_searches.clear();
}

void Matches::read_clips(Database& database, IKinematicsAnimated& skeleton)
{
    const size_t count = m_reading.of(database.left());
    std::atomic<u64> spent{};
    xr_parallel_for("motion matching: clips", TaskRange<size_t>(0, count), [&](const TaskRange<size_t>& part)
    {
        const u64 begun = CPU::QPC();
        for (size_t i = part.begin(); i < part.end(); ++i)
            database.read(i, skeleton);
        spent.fetch_add(CPU::QPC() - begun, std::memory_order_relaxed);
    });
    m_reading.took(float(double(spent.load()) / double(CPU::qpc_freq)), count);
    database.was_read(count);
}

void Matches::run()
{
    const u32 now = Device.dwTimeGlobal;
    // The time of the game stands: so does everybody.
    if (std::exchange(m_ran_at, now) == now)
        return;

    Person* reader = nullptr;
    for (Person* const person : m_people)
    {
        const bool asks = std::exchange(person->asks, false);
        if (!there(*person))
            continue;
        if (!reader && person->database->reads(*person->skeleton, Device.dwFrame))
            reader = person;
        if (asks && on_his_own(*person))
            prepare(*person, now);
    }
    if (reader)
        read_clips(*reader->database, *reader->skeleton);
    if (m_searches.empty())
        return;
    search_all(now);
    start_found(now);
}

StalkerMatcher::StalkerMatcher(CAI_Stalker& stalker) : m_memory(std::make_unique<Memory>(stalker))
{
    Matches::all().join(*m_memory);
}

StalkerMatcher::~StalkerMatcher() { Matches::all().leave(*m_memory); }

void StalkerMatcher::model(IKinematicsAnimated* const skeleton) { Matches::all().model(*m_memory, skeleton); }

bool StalkerMatcher::has(const Set set) const
{
    return set != Set::None && set < Set::Count && m_memory->database && m_memory->database->clips_of(set);
}

void StalkerMatcher::ask(const Request& request)
{
    m_memory->request = request;
    m_memory->asks = request.set != Set::None && request.set < Set::Count;
}

void StalkerMatcher::rest()
{
    m_memory->asks = false;
    if (m_memory->followed != Set::None)
        m_memory->begin_anew(Set::None);
}

void run_matches() { Matches::all().run(); }
