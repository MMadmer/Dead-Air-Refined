// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "StdAfx.h"

#include "creature/ai/monsters/strike.h"

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/RenderVisual.h"
#include "alife/ai_trace.h"
#include "creature/ai/monsters/ai_monster_utils.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/PHMovementControl.h"
#include "object/entity_alive.h"
#include "xrCDB/xr_area.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Animation/SkeletonMotionDefs.hpp"
#include "xrCore/BoneSet.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace strike
{
namespace
{
// configs\engine\beast_blows.ltx
struct Signs
{
    Fvector2 thickness;
    float least_speed;
    float strong, together, leads;
    float forward, across;
    float low, low_worth;
    float thrust, spare;
    float near_reach;
    float limb;
    float spare_by_row, spare_by_clip;

    void Read(const Tuning::Section& in)
    {
        in(thickness, "thickness", 0.f, 1.f);
        in(least_speed, "least_speed");
        in(strong, "strong", 0.f, 1.f);
        in(together, "together");
        in(leads, "leads");
        in(forward, "forward");
        in(across, "across");
        in(low, "low");
        in(low_worth, "low_worth");
        in(thrust, "thrust", 0.f);
        in(spare, "spare", 0.f);
        in(near_reach, "near_reach");
        in(limb, "limb");
        in(spare_by_row, "spare_by_row");
        in(spare_by_clip, "spare_by_clip");
    }
};
const Tuning::Table<Signs> g_signs{"engine_beast_blow_found"};

struct Victim
{
    float height;
    Fvector2 half_across;
    float least_trunk, leg;
    shared_str pelvis;
    std::array<shared_str, 2> feet;

    void Read(const Tuning::Section& in)
    {
        in(height, "height");
        in(half_across, "half_across", 0.f, 10.f);
        in(least_trunk, "least_trunk");
        in(leg, "leg");
        in(pelvis, "pelvis");
        in(feet, "feet");
    }
};
const Tuning::Table<Victim> g_victim{"engine_beast_victim"};

// The bones with a shape past which no other has one: the ends of the limbs, the head, the tail.
xr_vector<End> ends_of(IKinematics& model)
{
    const auto shaped = [&](const u16 bone) { return model.LL_GetData(bone).shape.type != SBoneShape::stNone; };

    const u16 bones = model.LL_BoneCount();
    BoneSet inner;
    for (u16 bone = 0; bone < bones; ++bone)
    {
        if (!shaped(bone))
            continue;
        for (u16 up = model.LL_GetData(bone).GetParentID(); up < bones && !inner.test(up);
             up = model.LL_GetData(up).GetParentID())
            inner.set(up);
    }

    xr_vector<End> ends;
    for (u16 bone = 0; bone < bones; ++bone)
    {
        if (inner.test(bone) || !shaped(bone))
            continue;
        const SBoneShape& shape = model.LL_GetData(bone).shape;
        End end{.bone = bone};
        switch (shape.type)
        {
        case SBoneShape::stBox:
            end.at = shape.box.m_translate;
            end.thickness = std::min({shape.box.m_halfsize.x, shape.box.m_halfsize.y, shape.box.m_halfsize.z});
            break;
        case SBoneShape::stSphere:
            end.at = shape.sphere.P;
            end.thickness = shape.sphere.R;
            break;
        default:
            end.at = shape.cylinder.m_center;
            end.thickness = shape.cylinder.m_radius;
            break;
        }
        end.thickness = std::clamp(end.thickness, g_signs->thickness.x, g_signs->thickness.y);
        ends.push_back(end);
    }
    return ends;
}

// Where the ends of a beast are at the frames of a clip, from its feet.
class Clip
{
    u32 m_first, m_frames, m_ends;
    xr_vector<Fvector> m_places;

public:
    Clip(IKinematicsAnimated& model, const MotionID motion, const u32 first, const u32 past, const std::span<const End> limbs)
        : m_first(first), m_frames(past - first), m_ends(u32(limbs.size())), m_places(size_t(m_frames) * limbs.size())
    {
        Fmatrix pose[BoneSet::capacity];
        for (u32 frame = 0; frame < m_frames; ++frame)
        {
            model.LL_MotionPose(motion, float(m_first + frame) * SAMPLE_SPF, pose);
            for (u32 end = 0; end < m_ends; ++end)
                pose[limbs[end].bone].transform_tiny(m_places[size_t(frame) * m_ends + end], limbs[end].at);
        }
    }

    [[nodiscard]] u32 frames() const { return m_frames; }
    [[nodiscard]] u32 ends() const { return m_ends; }
    // Seconds of the clip.
    [[nodiscard]] float moment(const u32 frame) const { return float(m_first + frame) * SAMPLE_SPF; }
    [[nodiscard]] const Fvector& place(const u32 frame, const u32 end) const
    {
        return m_places[size_t(frame) * m_ends + end];
    }
    // Metres a second of the clip.
    [[nodiscard]] Fvector velocity(const u32 frame, const u32 end) const
    {
        const u32 before = frame ? frame - 1 : 0, after = std::min(frame + 1, m_frames - 1);
        return Fvector()
            .sub(place(after, end), place(before, end))
            .mul(after > before ? SAMPLE_FPS / float(after - before) : 0.f);
    }
};

Strike read(IKinematicsAnimated& model, const Row& row, const std::span<const End> ends)
{
    const Signs& by = *g_signs;
    Strike strike{.row = row, .share = row.time};
    const u32 frames = model.LL_MotionFrames(row.motion);
    const float length = model.get_animation_length(row.motion);
    if (ends.empty() || frames < 3 || length < EPS)
        return strike;

    const float total = float(frames) * SAMPLE_SPF;
    const u32 past = std::clamp(u32(std::ceil(std::max(row.until, 0.f) * float(frames))), 3u, frames);
    const u32 first = std::min(u32(std::max(row.time * total - by.spare, 0.f) * SAMPLE_FPS), past - 3);
    const Clip clip(model, row.motion, first, past, ends);
    const Fvector ahead = Fvector().setHP(row.yaw, 0.f);

    float outmost = 0.f;
    for (u32 frame = 0; frame < clip.frames(); ++frame)
        for (u32 end = 0; end < clip.ends(); ++end)
            outmost = std::max(outmost, clip.place(frame, end).dotproduct(ahead));
    if (outmost < EPS_L)
        return strike;
    float size = outmost;
    for (u32 end = 0; end < clip.ends(); ++end)
        for (u32 other = 0; other < end; ++other)
            size = std::max(size, clip.place(0, end).distance_to(clip.place(0, other)));

    // How much of a strike an end is at a frame: it goes at the victim, or across in front of the beast.
    const auto worth = [&](const u32 frame, const u32 end) {
        const Fvector& place = clip.place(frame, end);
        const float out = place.dotproduct(ahead) / outmost;
        if (out < by.forward)
            return 0.f;
        const Fvector velocity = clip.velocity(frame, end);
        const float to = velocity.dotproduct(ahead);
        const float across = Fvector().mad(velocity, ahead, -to).magnitude();
        float highest = 0.f;
        for (u32 other = 0; other < clip.ends(); ++other)
            highest = std::max(highest, clip.place(frame, other).y);
        return (std::max(to, 0.f) + by.across * across * out) *
            (place.y < by.low * highest ? by.low_worth : 1.f);
    };
    xr_vector<float> best(clip.frames());
    for (u32 frame = 0; frame < clip.frames(); ++frame)
        for (u32 end = 0; end < clip.ends(); ++end)
            best[frame] = std::max(best[frame], worth(frame, end));
    const float strongest = *std::ranges::max_element(best);
    if (strongest * total / length < by.least_speed * size)
        return strike;

    u32 fastest = 0;
    while (best[fastest] < by.strong * strongest || (fastest && best[fastest] < best[fastest - 1]) ||
        (fastest + 1 < clip.frames() && best[fastest] < best[fastest + 1]))
        ++fastest;

    struct Share
    {
        u32 end;
        float worth, out;
    };
    xr_vector<Share> shares;
    for (u32 end = 0; end < clip.ends(); ++end)
    {
        Share share{.end = end, .worth = 0.f, .out = -flt_max};
        for (u32 frame = fastest > 2 ? fastest - 2 : 0; frame < std::min(fastest + 3, clip.frames()); ++frame)
        {
            share.worth = std::max(share.worth, worth(frame, end));
            share.out = std::max(share.out, clip.place(frame, end).dotproduct(ahead));
        }
        shares.push_back(share);
    }
    const Share foremost = *std::ranges::max_element(shares, {}, &Share::out);
    std::ranges::sort(shares, std::ranges::greater{}, &Share::worth);
    const float leading = shares.front().worth;
    if (foremost.worth >= by.leads * leading)
        strike.ends[strike.count++] = ends[foremost.end];
    for (const Share& share : shares)
        if (share.end != foremost.end && share.worth >= by.together * leading && strike.count < most_ends)
            strike.ends[strike.count++] = ends[share.end];

    u32 farthest = fastest;
    for (u32 frame = fastest; frame < std::min(fastest + u32(by.thrust * SAMPLE_FPS) + 1, clip.frames()); ++frame)
        for (const Share& share : shares)
        {
            const bool strikes = std::ranges::contains(strike.what(), ends[share.end].bone, &End::bone);
            const float out = clip.place(frame, share.end).dotproduct(ahead);
            if (!strikes || out <= strike.reach)
                continue;
            strike.reach = out;
            farthest = frame;
        }

    const float last = total - END_EPS - EPS; // a clip that ends stands there
    strike.moment = std::min(clip.moment(fastest), last);
    strike.window = {
        .opens = std::max(strike.moment - by.spare, 0.f), .closes = std::min(clip.moment(farthest) + by.spare, last)};
    strike.low = flt_max;
    for (u32 frame = 0; frame < clip.frames(); ++frame)
        for (u32 end = 0; end < clip.ends(); ++end)
        {
            const Fvector& place = clip.place(frame, end);
            if (clip.moment(frame) >= strike.window.opens && clip.moment(frame) <= strike.window.closes &&
                place.dotproduct(ahead) >= by.near_reach * strike.reach &&
                std::ranges::contains(strike.what(), ends[end].bone, &End::bone))
                strike.low = std::min(strike.low, place.y);
        }
    if (row.distance > by.limb * strike.touches())
        strike.count = 0;
    else
        strike.share = strike.moment / total;
    return strike;
}

struct Way
{
    const IGameObject* beast;
    const IGameObject* victim;
    bool barred{};
};

// On through the beast itself and what lets a blow through, up to the victim or what stands before it.
bool look_along(collide::rq_result& result, void* data)
{
    Way& way = *static_cast<Way*>(data);
    if (result.O)
    {
        if (result.O == way.beast)
            return true;
        way.barred = result.O != way.victim;
        return false;
    }
    const CDB::TRI* const triangle = Level().ObjectSpace.GetStaticTris() + result.element;
    const SGameMtl* const material = GMLib.GetMaterialByIdx(triangle->face.material);
    way.barred = !material || !material->Flags.is(SGameMtl::flPassable);
    return !way.barred;
}
} // namespace

float Strike::touches() const
{
    float thickness = 0.f;
    for (const End& end : what())
        thickness = std::max(thickness, end.thickness);
    return reach + thickness + measure->trunk + measure->tolerance;
}

float Strike::lands_within() const
{
    const float by_row = row.distance - g_signs->spare_by_row;
    return plain() ? std::min(by_row, touches() - g_signs->spare_by_clip) : by_row;
}

Book::Book(IKinematics& model) : m_ends(ends_of(model)) {}

Strike Book::at(IKinematicsAnimated& model, const Row& row)
{
    const auto known = std::ranges::find(m_strikes, row, &Strike::row);
    return known != m_strikes.end() ? *known : m_strikes.emplace_back(read(model, row, m_ends));
}

std::shared_ptr<Book> book_of(const pcstr visual, IKinematics& model)
{
    static xr_map<xr_string, std::weak_ptr<Book>> books;
    std::erase_if(books, [](const auto& known) { return known.second.expired(); });
    std::weak_ptr<Book>& known = books[visual];
    std::shared_ptr<Book> book = known.lock();
    if (!book)
        known = book = std::make_shared<Book>(model);
    return book;
}

Body::Body(const CEntityAlive& creature)
{
    CEntityAlive& owner = const_cast<CEntityAlive&>(creature);
    const Fmatrix& stands = owner.XFORM();

    const Victim& victim = *g_victim;
    float across = measure->trunk, height = victim.height;
    if (CCharacterPhysicsSupport* const support = owner.character_physics_support())
    {
        const Fbox& box = support->movement()->Box();
        across = std::clamp(std::min(box.vMax.x - box.vMin.x, box.vMax.z - box.vMin.z) / 2.f,
            victim.half_across.x, victim.half_across.y);
        height = std::max(box.vMax.y - box.vMin.y, across);
    }

    // The trunk and the legs where the skeleton shows them: who sits, crouches or lies is not where his box is.
    if (IKinematics* const model = smart_cast<IKinematics*>(owner.Visual()))
    {
        const u16 pelvis = model->LL_BoneID(victim.pelvis), head = model->LL_BoneID(usual_head_bone());
        const auto place = [&](const u16 bone) {
            Fvector at;
            stands.transform_dir(at, model->LL_GetTransform(bone).c);
            return at;
        };
        if (pelvis != BI_NONE && head != BI_NONE && place(pelvis).distance_to(place(head)) > victim.least_trunk)
        {
            m_limbs[m_count++] = {place(pelvis), place(head), owner.cast_base_monster() ? across : measure->trunk};
            for (const shared_str& name : victim.feet)
                if (const u16 foot = model->LL_BoneID(name); foot != BI_NONE)
                    m_limbs[m_count++] = {place(pelvis), place(foot), victim.leg};
            return;
        }
    }

    m_limbs[m_count++] = {Fvector().mul(stands.j, across), Fvector().mul(stands.j, std::max(height - across, across)), across};
}

float Body::top() const
{
    float highest = 0.f;
    for (const Limb& limb : std::span<const Limb>(*this))
        highest = std::max(highest, std::max(limb.from.y, limb.to.y) + limb.radius);
    return highest;
}

bool reaches(const CGameObject& beast, const CEntityAlive& victim, collide::rq_results& found)
{
    Fvector from, to;
    beast.Center(from);
    victim.Center(to);
    const Fvector direction = Fvector().sub(to, from);
    const float range = direction.magnitude();
    if (range < EPS)
        return true;

    const collide::ray_defs ray(from, Fvector().mul(direction, 1.f / range), range, CDB::OPT_CULL, collide::rqtBoth);
    Way way{.beast = &beast, .victim = &victim};
    Level().ObjectSpace.RayQuery(found, ray, look_along, &way, nullptr, const_cast<CGameObject*>(&beast));
    return !way.barred;
}

void put_down(const CGameObject& beast, const MotionID motion, const float share, const float nearest, const bool hits)
{
    constexpr float thousand = 1000.f, farthest = 100.f; // m
    AiTrace::put(AiTrace::Event::Blow, beast.ID(), motion.val(), u32(std::clamp(share, 0.f, 1.f) * thousand),
        u32(std::clamp(nearest, 0.f, farthest) * thousand), hits);
}

void ask_pose(const CGameObject& creature)
{
    if (IKinematics* const model = smart_cast<IKinematics*>(creature.Visual()))
        model->AskPose();
}
} // namespace strike
