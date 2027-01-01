// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "FarStage.h"

#include "EffectStage.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"
#include "IRenderable.h"
#include "xr_object.h"

#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "Include/xrRender/RenderVisual.h"
#include "xrCDB/xrCDB.h"
#include "xrCore/Threading/TaskManager.hpp"
#include "xrCore/Tuning.h"
#include "xrMaterialSystem/GameMtlLib.h"

#include <algorithm>
#include <cmath>

using namespace crowd::far_life;

namespace
{
constexpr u32 of_fires = 1 << 16; // the targets of rays that are fires

// Who is shown as a figure and for how long (configs\engine\far_figures.ltx).
struct FarFigures
{
    float man, least_pixels, armed_pixels, slow_pixels;
    u32 slow_frames, unseen_frames;
    float ask_again, kept_unseen, waits_for_object, torch_held, kindled_within;
    u32 looks_a_tick, models_a_tick, forgotten;
    float enters_within, appears_within, turn, shown_closer, weapon_need;
    float settles, sits_still, reach_of_weapon, close_by, see_through;
    Fvector2 roof;
    xr_vector<shared_str> weapon_addons;

    void Read(const Tuning::Section& in)
    {
        in(man, "man", EPS);
        in(least_pixels, "least_pixels");
        in(armed_pixels, "armed_pixels");
        in(slow_pixels, "slow_pixels");
        in(slow_frames, "slow_frames", 1);
        in(unseen_frames, "unseen_frames", 1);
        in(ask_again, "ask_again");
        in(kept_unseen, "kept_unseen");
        in(waits_for_object, "waits_for_object");
        in(torch_held, "torch_held");
        in(kindled_within, "kindled_within");
        in(looks_a_tick, "looks_a_tick", 1);
        in(models_a_tick, "models_a_tick", 1);
        in(forgotten, "forgotten", 1);
        in(enters_within, "enters_within");
        in(appears_within, "appears_within");
        in(turn, "turn");
        in(shown_closer, "shown_closer");
        in(weapon_need, "weapon_need");
        in(settles, "settles");
        in(sits_still, "sits_still");
        in(reach_of_weapon, "reach_of_weapon");
        in(close_by, "close_by");
        in(see_through, "see_through");
        in(roof, "roof");
        in(weapon_addons, "weapon_addons");
    }
};
const Tuning::Table<FarFigures> g_far_figures{"engine_far_figures"};

// The motions the figures go by, the best first.
struct FarFigureMotions
{
    xr_vector<shared_str> standing, walking, striding, running, guarding, sitting, sleeping, head;
    shared_str arms, arms_standing, arms_walking, arms_striding, arms_running;
    xr_vector<shared_str> beast_standing, beast_walking, beast_running;

    void Read(const Tuning::Section& in)
    {
        in(standing, "standing");
        in(walking, "walking");
        in(striding, "striding");
        in(running, "running");
        in(guarding, "guarding");
        in(sitting, "sitting");
        in(sleeping, "sleeping");
        in(head, "head");
        in(arms, "arms");
        in(arms_standing, "arms_standing");
        in(arms_walking, "arms_walking");
        in(arms_striding, "arms_striding");
        in(arms_running, "arms_running");
        in(beast_standing, "beast_standing");
        in(beast_walking, "beast_walking");
        in(beast_running, "beast_running");
    }
};
const Tuning::Table<FarFigureMotions> g_far_motions{"engine_far_figure_motions"};

// Their torches and camp fires as points of light and what these light on the ground.
struct FarFigureLights
{
    Fvector torch_color, fire_color;
    float torch_radius, fire_radius, patch_reach;
    Fvector2 torch_takes_over, fire_takes_over; // the light of the object itself between these
    float torch_ahead, torch_height, torch_patch_ahead, torch_patch_height, torch_patch_bright;
    Fvector2 torch_patch;
    float fire_box, flames_height, flicker_rate;
    Fvector2 flicker;
    float by_day, fire_patch, fire_patch_height, fire_patch_bright;

    void Read(const Tuning::Section& in)
    {
        in(torch_color, "torch_color");
        in(fire_color, "fire_color");
        in(torch_radius, "torch_radius");
        in(fire_radius, "fire_radius");
        in(patch_reach, "patch_reach");
        in(torch_takes_over, "torch_takes_over");
        in(fire_takes_over, "fire_takes_over");
        in(torch_ahead, "torch_ahead");
        in(torch_height, "torch_height");
        in(torch_patch_ahead, "torch_patch_ahead");
        in(torch_patch_height, "torch_patch_height");
        in(torch_patch_bright, "torch_patch_bright");
        in(torch_patch, "torch_patch");
        in(fire_box, "fire_box");
        in(flames_height, "flames_height");
        in(flicker_rate, "flicker_rate");
        in(flicker, "flicker");
        in(by_day, "by_day");
        in(fire_patch, "fire_patch");
        in(fire_patch_height, "fire_patch_height");
        in(fire_patch_bright, "fire_patch_bright");
    }
};
const Tuning::Table<FarFigureLights> g_far_figure_lights{"engine_far_figure_lights"};

// The figure keeps the pixels the object leaves (vis_data::rest).
void share_out(IRenderVisual& visual, const float share, const bool rest)
{
    const auto set = [&](IRenderVisual& part) {
        vis_data& vis = part.getVisData();
        vis.share = share;
        vis.rest = rest;
    };
    set(visual);
    for (u8 i = 0; IRenderVisual* const part = visual.getSubModel(i); ++i)
        set(*part);
}

template <typename Function>
void each_motion(IKinematicsAnimated& body, Function&& function)
{
    for (u32 part = 0; part < MAX_PARTS; ++part)
        for (u32 i = 0; i < body.LL_PartBlendsCount(part); ++i)
            if (const BlendRef motion = body.LL_PartBlend(part, i))
                function(part, *motion);
}

bool hides(const void*, const u32 material)
{
    const SGameMtl* const known = GMLib.GetMaterialByIdx(u16(material));
    return !known || known->fVisTransparencyFactor < g_far_figures->see_through;
}

bool has_roof_over(const Fvector& place)
{
    const auto& [least, most] = g_far_figures->roof;
    const Fvector from{place.x, place.y + least, place.z};
    CDB::RAY_HIT hit;
    return CDB::ray_nearest(0, *g_pWorld->ObjectSpace.GetStaticModel(), from, {0, 1, 0}, most, &hides, nullptr, hit);
}

effects::Box box_of(const Fbox& box, const float wider = 0)
{
    return {{box.vMin.x - wider, box.vMin.y - wider, box.vMin.z - wider}, {box.vMax.x + wider, box.vMax.y + wider, box.vMax.z + wider}};
}

Fbox box_round(const Fvector& place, const float radius)
{
    Fbox box;
    box.set(place, place);
    return box.grow(radius);
}

float share_between(const Fvector2& ends, const float distance)
{
    return std::clamp((distance - ends.x) / (ends.y - ends.x), 0.f, 1.f);
}
} // namespace

class FarStage::Figure final : public SpatialBase, public RenderableBase
{
    enum Deed : u8
    {
        Standing,
        Guarding,
        Sitting,
        Sleeping,
        Walking,
        Striding,
        Running,
        Deeds // of them all, and as one of them that he does what the object did
    };

    struct Cycle
    {
        MotionID whole; // the legs alone when there is one for the arms
        MotionID arms;
    };

    std::array<Cycle, Deeds> m_cycles;
    MotionID m_head;
    Deed m_deed = Deeds;
    Gait m_gait;
    float m_still = 0, m_rate = 1, m_share = 0;
    std::array<u16, 2> m_grip{BI_NONE, BI_NONE};
    IRenderVisual* m_weapon = nullptr;
    bool m_is_armed = false;

    IKinematicsAnimated& body() const { return *renderable.visual->dcast_PKinematicsAnimated(); }
    IKinematics& bones() const { return *renderable.visual->dcast_PKinematics(); }

    void find_motions(Kind kind);
    Deed deed_of(Pastime pastime) const;
    void play(Deed deed);
    void set_rate(float rate);
    void place_at(const Fmatrix& place);
    void show();
    Fmatrix weapon_place() const;

public:
    const u16 id, squad;
    const u32 jumps;
    const Look look;
    u32 used = 0;            // the tick
    float unseen = 0;        // seconds
    float waits = 0, handed = 0; // seconds, for the object and since it has come
    bool leaves = false;     // somebody else is he now

    // Of the visual alone nothing is to be seen until it is kept or fades in.
    Figure(u16 person, const Squad& his, const Look& his_look, IRenderVisual* visual);
    ~Figure() override;

    // Whether a body of this model can go at all.
    static bool can_be(IRenderVisual& visual, Kind kind);

    void stand(const Walker& walker, float dt, float pixels);
    void go_on_as(const Departed& object);
    // Towards the place of the object that takes over, where it is close by.
    void follow(const Fmatrix& object, float share);
    void fade(float by);
    void keep(float share);
    void hide();
    void idle();
    void arm(IRenderVisual* weapon);
    bool is_shown() const { return spatial_registered(); }
    bool wants_weapon() const { return !m_weapon && m_grip[0] != BI_NONE && m_grip[1] != BI_NONE; }

    IRenderable* dcast_Renderable() override { return this; }
    bool renderable_ShadowReceive() override { return true; }
    void renderable_Parts(SceneParts& parts) override
    {
        parts.add(*this, renderable.visual, renderable.xform);
        if (m_weapon && m_is_armed)
            parts.add(*this, m_weapon, weapon_place());
    }
};

FarStage::Figure::Figure(const u16 person, const Squad& his, const Look& his_look, IRenderVisual* const visual)
    : SpatialBase(g_pGamePersistent->SpatialSpace), id(person), squad(his.report.id), jumps(his.jumps), look(his_look)
{
    renderable.visual = visual;
    spatial.type = STYPE_RENDERABLE;
    find_motions(his.report.kind);
    for (u32 i = 0; i < m_grip.size(); ++i)
        if (look.grip[i].size())
            m_grip[i] = bones().LL_BoneID(look.grip[i]);
    show();
}

FarStage::Figure::~Figure()
{
    hide();
    if (m_weapon)
        GEnv.Render->model_Delete(m_weapon);
}

bool FarStage::Figure::can_be(IRenderVisual& visual, const Kind kind)
{
    IKinematicsAnimated* const skeleton = visual.dcast_PKinematicsAnimated();
    const auto has = [skeleton](const xr_vector<shared_str>& names) {
        return std::ranges::any_of(names, [skeleton](const shared_str& name) { return skeleton->ID_Cycle_Safe(name.c_str()).valid(); });
    };
    const FarFigureMotions& motions = *g_far_motions;
    return skeleton && (kind == Kind::Person ? has(motions.walking) && has(motions.standing) : has(motions.beast_standing) && has(motions.beast_walking));
}

void FarStage::Figure::find_motions(const Kind kind)
{
    const FarFigureMotions& motions = *g_far_motions;
    const auto first = [this](const xr_vector<shared_str>& names, const size_t from = 0) {
        for (size_t i = 0; i < names.size(); ++i)
            if (const MotionID motion = body().ID_Cycle_Safe(names[(from + i) % names.size()].c_str()); motion.valid())
                return motion;
        return MotionID();
    };
    if (kind == Kind::Beast)
    {
        m_cycles[Standing].whole = first(motions.beast_standing);
        m_cycles[Walking].whole = first(motions.beast_walking);
        m_cycles[Running].whole = first(motions.beast_running);
    }
    else
    {
        const auto holding = [&](const u32 slot, const shared_str& deed) {
            string64 name;
            xr_sprintf(name, "%s%u_%s", motions.arms.c_str(), slot, deed.c_str());
            return body().ID_Cycle_Safe(name);
        };
        const auto arms = [&](const shared_str& deed) {
            const shared_str& still = motions.arms_standing;
            for (const MotionID& motion : {holding(look.weapon_slot, deed), holding(look.weapon_slot, still), holding(0, still)})
                if (motion.valid())
                    return motion;
            return MotionID();
        };
        m_head = first(motions.head);
        m_cycles[Standing] = {first(motions.standing), arms(motions.arms_standing)};
        m_cycles[Walking] = {first(motions.walking), arms(motions.arms_walking)};
        m_cycles[Striding] = {first(motions.striding), arms(motions.arms_striding)};
        m_cycles[Running] = {first(motions.running), arms(motions.arms_running)};
        m_cycles[Guarding].whole = first(motions.guarding);
        m_cycles[Sitting].whole = first(motions.sitting, size_t(lot(id, 5) * float(motions.sitting.size())));
        m_cycles[Sleeping].whole = first(motions.sleeping);
    }
    for (Cycle& cycle : m_cycles)
        if (!cycle.whole.valid())
            cycle = m_cycles[&cycle - m_cycles.data() > Walking ? Walking : Standing];
}

FarStage::Figure::Deed FarStage::Figure::deed_of(const Pastime pastime) const
{
    switch (m_gait.kind)
    {
    case Gait::Walks: return Walking;
    case Gait::Strides: return Striding;
    case Gait::Runs: return Running;
    case Gait::Stands: break;
    }
    if (m_still < g_far_figures->settles)
        return Standing;
    switch (pastime)
    {
    case Pastime::Guards: return Guarding;
    case Pastime::Sits: return Sitting;
    case Pastime::Sleeps: return Sleeping;
    case Pastime::Stands:
    case Pastime::Walks: break;
    }
    return Standing;
}

void FarStage::Figure::play(const Deed deed)
{
    const bool is_first = m_deed == Deeds && !body().LL_PartBlendsCount(0);
    const Cycle& cycle = m_cycles[deed];
    const auto begin = [&](const MotionID& motion) {
        if (motion.valid())
            body().PlayCycle(motion, !is_first);
    };
    begin(cycle.whole);
    begin(cycle.arms);
    if (cycle.arms.valid())
        begin(m_head);
    m_deed = deed;
    m_rate = 1;
    // No two of them keep step.
    if (is_first)
        each_motion(body(), [this](u32, CBlend& motion) { motion.timeCurrent = motion.timeTotal * lot(id, 9); });
}

void FarStage::Figure::set_rate(const float rate)
{
    if (fsimilar(rate, m_rate, 0.02f))
        return;
    m_rate = rate;
    const Cycle& cycle = m_cycles[m_deed];
    each_motion(body(), [&](u32, CBlend& motion) {
        if (motion.motionID == cycle.whole || motion.motionID == cycle.arms)
            motion.speed = body().LL_GetMotionDef(motion.motionID)->Speed() * rate;
    });
}

void FarStage::Figure::place_at(const Fmatrix& place)
{
    renderable.xform = place;
    const Fsphere& around = renderable.visual->getVisData().sphere;
    place.transform_tiny(spatial.sphere.P, around.P);
    spatial.sphere.R = around.R + (m_weapon ? g_far_figures->reach_of_weapon : 0);
    if (spatial_registered())
        spatial_move();
    else
        spatial_register();
}

void FarStage::Figure::stand(const Walker& walker, const float dt, const float pixels)
{
    const FarFigures& rules = *g_far_figures;
    const bool is_new = !is_shown();
    m_gait = crowd::far_life::gait(look, walker.speed, m_gait.kind);
    m_still = m_gait.kind != Gait::Stands ? 0.f : is_new ? flt_max : m_still + dt;
    if (const Deed deed = deed_of(walker.member.pastime); deed != m_deed)
        play(deed);
    set_rate(m_gait.rate);
    m_is_armed = pixels >= rules.armed_pixels && m_deed != Sitting && m_deed != Sleeping;
    bones().HoldPose(!is_new && pixels < rules.slow_pixels && (Device.dwFrame + id) % rules.slow_frames);

    Fmatrix place;
    place.setHPB(walker.yaw, 0, 0);
    place.translate_over(walker.place);
    place_at(place);
    unseen = waits = handed = 0;
}

void FarStage::Figure::go_on_as(const Departed& object)
{
    for (u16 part = 0; part < MAX_PARTS; ++part)
        if (const Playing& was = object.playing[part]; was.motion.valid())
            if (const BlendRef motion = body().LL_PlayCycle(part, was.motion, FALSE, nullptr, nullptr))
            {
                motion->timeCurrent = std::min(was.time, motion->timeTotal);
                motion->speed = was.speed;
            }
}

void FarStage::Figure::follow(const Fmatrix& object, const float share)
{
    if (renderable.xform.c.distance_to(object.c) > g_far_figures->close_by)
        return;
    Fmatrix place = share < 0.5f ? renderable.xform : object;
    place.c.lerp(renderable.xform.c, object.c, share);
    place_at(place);
}

void FarStage::Figure::show()
{
    share_out(*renderable.visual, m_share, true);
    if (m_weapon)
        share_out(*m_weapon, m_share, true);
}

void FarStage::Figure::keep(const float share)
{
    if (m_share == share)
        return;
    m_share = share;
    show();
}

void FarStage::Figure::fade(const float by)
{
    keep(std::clamp(m_share + by, 0.f, 1.f));
    if (m_share <= 0)
        hide();
}

void FarStage::Figure::hide()
{
    if (spatial_registered())
        spatial_unregister();
}

void FarStage::Figure::idle()
{
    if (m_deed >= Walking)
        play(Standing);
}

void FarStage::Figure::arm(IRenderVisual* const weapon)
{
    m_weapon = weapon;
    // The model has every addon there is for it.
    if (IKinematics* const parts = PKinematics(weapon))
        for (const shared_str& addon : g_far_figures->weapon_addons)
            if (const u16 bone = parts->LL_BoneID(addon); bone != BI_NONE)
                parts->LL_SetBoneVisible(bone, FALSE, TRUE);
    show();
}

// As CWeapon::put_in_hands has it. A view asks for it once the poses of the frame stand.
Fmatrix FarStage::Figure::weapon_place() const
{
    IKinematics& skeleton = bones();
    skeleton.CalculateBones();
    const Fmatrix &hand = skeleton.LL_GetTransform(m_grip[0]), &other = skeleton.LL_GetTransform(m_grip[1]);
    Fvector along = Fvector().sub(other.c, hand.c);
    Fmatrix held = renderable.xform;
    if (along.magnitude() < EPS_L)
        renderable.xform.transform_tiny(held.c, hand.c);
    else
    {
        along.normalize();
        const Fvector right = Fvector().crossproduct(hand.j, along);
        Fvector up = Fvector().crossproduct(along, right);
        up.normalize();
        held.set(right, up, along, hand.c);
        held.mulA_43(renderable.xform);
    }
    return Fmatrix().mul_43(held, look.weapon_place);
}

void FarStage::Model::announce(const float need)
{
    if (m_state != State::Unasked)
        return;
    m_state = State::Missing;
    if (!m_name.size())
        return;
    string_path file, found;
    strconcat(sizeof(file), file, m_name.c_str(), strext(m_name.c_str()) ? "" : ".ogf");
    if (!FS.exist(found, "$game_meshes$", file))
        return;
    m_state = State::Asked;
    m_coming = GEnv.Render->model_Announce(m_name.c_str(), {.priority = Assets::Priority::Announced, .need = need, .of_level = true});
}

IRenderVisual* FarStage::Model::take(u32& models_left)
{
    if (m_state != State::Asked || !models_left || Assets::lane().pending(m_coming))
        return nullptr;
    --models_left;
    m_state = State::Unasked;
    return GEnv.Render->model_Create(m_name.c_str());
}

FarStage::FarStage(const crowd::Ways& ways) : m_squads(ways) {}

FarStage::~FarStage() { leave(); }

void FarStage::begin(std::unique_ptr<const Source> source, const std::span<const FireAt> fires)
{
    leave();
    m_source = std::move(source);
    m_reading.begin();
    m_reading.all(*m_source, m_squads);
    for (const FireAt& fire : fires)
        m_fires.push_back({fire.id, fire.place, has_roof_over(fire.place)});
}

void FarStage::leave()
{
    if (!m_source)
        return;
    rest();
    m_people.clear();
    m_squads.clear();
    m_player.forget();
    m_fires.clear();
    m_departures = 0;
    m_is_told = false;
    m_source.reset();
}

// Nothing of it is seen, and nothing is under way.
void FarStage::rest()
{
    if (!m_sent.empty())
        TaskScheduler->Wait(m_answering);
    m_sent = {};
    while (!m_figures.empty())
        remove_figure(m_figures.size() - 1);
    m_torches.clear();
    m_lights.clear();
    if (std::exchange(m_has_shone, false))
        GEnv.Render->ShowFarLights({});
}

void FarStage::tell(const Facts& facts)
{
    m_facts = facts;
    m_is_told = true;
}

void FarStage::tell_torch(const u16 person, const bool is_lit)
{
    const auto known = std::ranges::find(m_torches, person, &Torch::person);
    if (known == m_torches.end())
        m_torches.push_back({person, is_lit, 0});
    else if (is_lit || m_now >= known->held_until)
        known->is_lit = is_lit;
}

void FarStage::tell_fire(const u16 fire, const bool burns)
{
    if (const auto known = std::ranges::find(m_fires, fire, &Fire::id); known != m_fires.end())
    {
        known->is_told = true;
        known->told = burns;
    }
}

void FarStage::object_goes(const IGameObject& object)
{
    IRenderVisual* const visual = m_source ? object.Visual() : nullptr;
    IKinematicsAnimated* const body = visual ? visual->dcast_PKinematicsAnimated() : nullptr;
    if (!body || m_departures == m_departed.size())
        return;
    Departed& one = m_departed[m_departures++];
    one = {object.ID(), object.cNameVisual(), object.XFORM(), {}};
    each_motion(*body, [&](const u32 part, const CBlend& motion) {
        if (Playing& most = one.playing[part]; motion.blendAmount > most.amount)
            most = {motion.motionID, motion.timeCurrent, motion.speed, motion.blendAmount};
    });
}

void FarStage::go_on(const float dt, const effects::Viewer& viewer)
{
    if (!std::exchange(m_is_told, false) || !m_source)
        return;
    ++m_tick;
    take_answers();
    if (reach() <= m_facts.online)
    {
        rest();
        m_departures = 0;
        return;
    }
    m_looks_left = g_far_figures->looks_a_tick;
    m_models_left = g_far_figures->models_a_tick;
    m_player.go_on(m_facts.player, m_facts.online, dt);
    m_squads.begin(dt, m_player);
    m_now = float(m_squads.now());
    m_reading.go_on(*m_source, m_squads);
    take_departed(viewer);

    m_candidates.clear();
    look_at_squads(dt, viewer);
    show_figures(dt, viewer);
    settle_figures(dt);
    watch_fires(dt);
    light_up(viewer);
    send_rays(viewer.position);

    if (const u32 forgotten = g_far_figures->forgotten; m_tick % forgotten == 0)
        std::erase_if(m_people, [this, forgotten](const auto& known) { return !known.second.figure && m_tick - known.second.used > forgotten; });
}

float FarStage::reach() const { return std::min(limits(ps_effects_quality).farthest, m_facts.farthest); }

float FarStage::pixels(const effects::Viewer& viewer, const float distance)
{
    return g_far_figures->man * viewer.size_at_one * float(Device.dwHeight) / std::max(distance, 1.f);
}

Verdict* FarStage::verdict(const u32 target)
{
    if (target & of_fires)
        return &m_fires[target ^ of_fires].sight;
    Squad* const squad = m_squads.find(u16(target));
    return squad ? &squad->sight : nullptr;
}

void FarStage::take_answers()
{
    if (m_sent.empty())
        return;
    TaskScheduler->Wait(m_answering);
    for (const Rays::Ray& ray : std::exchange(m_sent, {}))
        if (Verdict* const sight = ray.is_free ? verdict(ray.target) : nullptr)
            sight->seen_until = m_now + g_far_sight->grace;
}

void FarStage::send_rays(const Fvector& eye)
{
    m_sent = m_rays.choose(eye);
    if (m_sent.empty())
        return;
    m_sent_from = eye;
    for (const Rays::Ray& ray : m_sent)
        if (Verdict* const sight = verdict(ray.target))
            sight->asked_at = m_now;
    m_answering = TaskScheduler->AddTask("Far life: rays", [this] { answer_rays(); });
}

void FarStage::answer_rays() const
{
    const CDB::MODEL& level = *g_pWorld->ObjectSpace.GetStaticModel();
    for (Rays::Ray& ray : m_sent)
    {
        const Fvector way = Fvector().sub(ray.to, m_sent_from).normalize_safe();
        CDB::RAY_HIT hit;
        ray.is_free = !CDB::ray_nearest(0, level, m_sent_from, way, ray.range, &hides, nullptr, hit);
    }
}

void FarStage::look_at_squads(const float dt, const effects::Viewer& viewer)
{
    for (Squad& squad : m_squads.all())
    {
        if (!squad.report.is_online)
        {
            look_at(squad, dt, viewer);
            continue;
        }
        // Its members are on their way: the figures wait for them, and the torches burn on.
        squad.sight.is_in_view = false;
        if (std::exchange(squad.is_shown, false))
            for (const Walker& walker : squad.all())
                if (walker.is_placed && has_torch(squad, walker))
                {
                    std::erase_if(m_torches, [&](const Torch& torch) { return torch.person == walker.member.id; });
                    m_torches.push_back({walker.member.id, true, m_now + g_far_figures->torch_held, walker.place, {-std::sin(walker.yaw), 0, std::cos(walker.yaw)}});
                }
    }
}

void FarStage::look_at(Squad& squad, const float dt, const effects::Viewer& viewer)
{
    const FarFigures& rules = *g_far_figures;
    // Whoever is not in the picture goes on by every few frames.
    squad.saved += dt;
    if (squad.sight.is_in_view || (m_tick + squad.report.id) % rules.unseen_frames == 0)
        m_squads.go_on(squad, std::exchange(squad.saved, 0.f));

    Fvector centre;
    squad.box.getcenter(centre);
    squad.distance = viewer.position.distance_to(centre);
    const bool was_in_view = squad.sight.is_in_view, is_large = pixels(viewer, squad.distance) >= rules.least_pixels;
    const bool may_be_seen = squad.distance < reach() * (was_in_view ? 1.f : rules.enters_within) && (is_large || (squad.report.kind == Kind::Person && is_dark()));
    const bool is_in_view = may_be_seen && viewer.sees(box_of(squad.box)) && GEnv.Render->BoxMayBeSeen(squad.box);
    // The models are asked for as soon as a quick turn of the head could show them.
    if (may_be_seen && is_large && viewer.sees(box_of(squad.box, squad.distance * rules.turn)))
        for (const Walker& walker : squad.all())
            if (Someone* const one = someone(walker.member.id, squad); one && !one->figure)
                one->body.announce(1 / (1 + squad.distance));

    squad.sight.look(is_in_view, m_now);
    if (is_in_view && squad.count && m_now - squad.sight.asked_at > rules.ask_again)
    {
        const Walker& asks = squad.walkers[m_tick % squad.count];
        m_rays.ask(squad.report.id, squad.sight, asks.is_placed ? asks.place : centre);
    }
    if (!squad.sight.shows(m_now))
    {
        put_away(squad);
        return;
    }
    squad.is_shown = true;
    for (Walker& walker : squad.all())
        if (!walker.is_placed)
            m_squads.place(squad, walker);
    m_squads.walk(squad, dt);
    if (!is_large)
        return;
    // Whoever comes in at the side of the picture is there; who has come near enough appears little by little.
    const bool has_entered = !was_in_view && squad.distance < reach() * rules.appears_within;
    for (const Walker& walker : squad.all())
        if (walker.is_placed)
            m_candidates.push_back({squad.distance, &squad, &walker, has_entered});
}

void FarStage::put_away(Squad& squad)
{
    if (!std::exchange(squad.is_shown, false))
        return;
    for (Walker& walker : squad.all())
    {
        walker.is_placed = false;
        if (const auto known = m_people.find(walker.member.id); known != m_people.end() && known->second.figure)
            known->second.figure->hide();
    }
}

FarStage::Someone* FarStage::someone(const u16 id, const Squad& squad)
{
    const auto known = m_people.find(id);
    if (known != m_people.end() && known->second.jumps == squad.jumps)
    {
        known->second.used = m_tick;
        return &known->second;
    }
    if (!m_looks_left)
        return nullptr;
    --m_looks_left;
    // He may have changed while nobody looked. His figure is of the one he was.
    Someone& one = m_people[id];
    if (one.figure)
        one.figure->leaves = true;
    const Look look = m_source->look(id);
    one = {look, squad.jumps, m_tick, Model(look.visual), Model(look.weapon)};
    return &one;
}

bool FarStage::has_torch(const Squad& squad, const Walker& walker)
{
    const Member& member = walker.member;
    if (squad.report.kind != Kind::Person || !is_dark() || member.keeps_dark)
        return false;
    if (walker.speed < g_far_figures->sits_still && (member.pastime == Pastime::Sits || member.pastime == Pastime::Sleeps))
        return false;
    const Someone* const one = someone(member.id, squad);
    return one && one->look.may_have_torch;
}

// The figures of those who have just gone begin as they were seen last.
void FarStage::take_departed(const effects::Viewer& viewer)
{
    const u32 count = std::exchange(m_departures, 0);
    if (!count)
        return;
    u32 members_left = most_members * u32(m_departed.size());
    for (size_t i = m_squads.all().size(); i--;)
    {
        const Report& known = m_squads.all()[i].report;
        if (!known.is_online)
            continue;
        const u16 id = known.id;
        if (Report report; m_source->read(id, report))
            m_squads.take(report, *m_source, members_left);
        else
            m_squads.forget(id);
    }
    // A squad may have come and gone without having been found.
    for (const Departed& gone : std::span(m_departed).first(count))
    {
        const auto has_him = [&](Squad& squad) { return std::ranges::contains(squad.all(), gone.id, [](const Walker& walker) { return walker.member.id; }); };
        if (std::ranges::any_of(m_squads.all(), has_him))
            continue;
        const u16 id = m_source->squad_of(gone.id);
        if (Report report; id != no_one && m_source->read(id, report) && report.is_here)
            m_squads.take(report, *m_source, members_left);
    }
    m_looks_left += count;
    for (Squad& squad : m_squads.all())
        for (Walker& walker : squad.all())
        {
            const auto gone = std::ranges::find(m_departed.begin(), m_departed.begin() + count, walker.member.id, &Departed::id);
            if (gone == m_departed.begin() + count || squad.report.is_online)
                continue;
            const Fvector& stood = gone->place.c;
            if (!m_squads.place_at(squad, walker, stood, std::atan2(-gone->place.k.x, gone->place.k.z)))
                continue;
            squad.is_shown = true;

            const float distance = viewer.position.distance_to(stood);
            Someone* const one = someone(walker.member.id, squad);
            if (!one || one->figure || pixels(viewer, distance) < g_far_figures->least_pixels || distance > reach() || !viewer.sees(box_of(box_round(stood, g_far_figures->man))))
                continue;
            IRenderVisual* const visual = GEnv.Render->model_Create(gone->visual.c_str());
            if (Figure* const figure = make(*one, squad, walker, visual))
            {
                figure->go_on_as(*gone);
                figure->keep(1);
            }
        }
}

FarStage::Figure* FarStage::make(Someone& one, const Squad& squad, const Walker& walker, IRenderVisual* visual)
{
    if (!Figure::can_be(*visual, squad.report.kind))
    {
        GEnv.Render->model_Delete(visual);
        one.body.refuse();
        return nullptr;
    }
    return one.figure = m_figures.emplace_back(std::make_unique<Figure>(walker.member.id, squad, one.look, visual)).get();
}

void FarStage::show_figures(const float dt, const effects::Viewer& viewer)
{
    for (Candidate& candidate : m_candidates)
        if (const Someone* const one = someone(candidate.walker->member.id, *candidate.squad); one && one->figure)
            candidate.distance *= g_far_figures->shown_closer;
    std::ranges::sort(m_candidates, {}, &Candidate::distance);
    const size_t most = std::min<size_t>(m_candidates.size(), limits(ps_effects_quality).figures);
    for (const Candidate& candidate : std::span(m_candidates).first(most))
    {
        const Squad& squad = *candidate.squad;
        const Walker& walker = *candidate.walker;
        Someone* const one = someone(walker.member.id, squad);
        if (!one || g_pGameLevel->Objects.net_Find(walker.member.id))
            continue;
        const float need = 1 / (1 + squad.distance), height = pixels(viewer, squad.distance);
        if (!one->figure)
        {
            one->body.announce(need);
            IRenderVisual* const visual = one->body.take(m_models_left);
            if (!visual || !make(*one, squad, walker, visual))
                continue;
        }
        Figure& figure = *one->figure;
        if (candidate.has_entered)
            figure.keep(1);
        else if (!figure.is_shown())
            figure.keep(0);
        if (height >= g_far_figures->armed_pixels && figure.wants_weapon())
        {
            one->weapon.announce(need * g_far_figures->weapon_need);
            if (IRenderVisual* const weapon = one->weapon.take(m_models_left))
                figure.arm(weapon);
        }
        figure.used = m_tick;
        figure.stand(walker, dt, height);
        figure.fade(dt / g_far_manners->handover);
    }
}

// Answers whether the object is there alone.
bool FarStage::hand_over(Figure& figure, const IGameObject& object, const float dt) const
{
    if (!figure.is_shown())
        return true;
    figure.handed += dt;
    const float share = handed_over(figure.handed);
    share_out(*object.Visual(), share, false);
    figure.follow(object.XFORM(), share);
    figure.keep(1 - share);
    return share >= 1;
}

void FarStage::settle_figures(const float dt)
{
    for (size_t i = m_figures.size(); i--;)
    {
        Figure& figure = *m_figures[i];
        const IGameObject* const object = figure.leaves ? nullptr : g_pGameLevel->Objects.net_Find(figure.id);
        const auto is_awaited = [&] {
            const Squad* const squad = figure.leaves ? nullptr : m_squads.find(figure.squad);
            return squad && squad->report.is_online && figure.waits < g_far_figures->waits_for_object;
        };
        bool is_over = false;
        if (object && object->Visual())
            is_over = hand_over(figure, *object, dt);
        else if (!figure.is_shown())
        {
            figure.unseen += dt;
            is_over = figure.leaves || figure.unseen > g_far_figures->kept_unseen;
        }
        else if (figure.used == m_tick)
            continue;
        else if (is_awaited())
        {
            figure.waits += dt;
            figure.idle();
        }
        else
            figure.fade(-dt / g_far_manners->handover);
        if (is_over)
            remove_figure(i);
    }
}

void FarStage::remove_figure(const size_t index)
{
    const Figure& figure = *m_figures[index];
    if (const auto known = m_people.find(figure.id); known != m_people.end() && known->second.figure == &figure)
        known->second.figure = nullptr;
    if (figure.handed > 0 && g_pGameLevel)
        if (const IGameObject* const object = g_pGameLevel->Objects.net_Find(figure.id); object && object->Visual())
            share_out(*object->Visual(), 1, false);
    if (index + 1 != m_figures.size())
        m_figures[index] = std::move(m_figures.back());
    m_figures.pop_back();
}

// One of them every frame, but for what the game tells of those that are real.
void FarStage::watch_fires(const float dt)
{
    if (m_fires.empty())
        return;
    const float held = g_far_figures->kindled_within;
    for (Fire& fire : m_fires)
        if (!g_pGameLevel->Objects.net_Find(fire.id))
        {
            fire.real_for = 0;
            fire.is_told = false;
        }
        else if ((fire.real_for += dt) >= held || (fire.is_told && fire.told))
            fire.burns = fire.is_told && fire.told;

    Fire& fire = m_fires[m_tick % m_fires.size()];
    const float since = m_now - std::exchange(fire.looked_at, m_now);
    if (fire.real_for > 0)
        return;
    const auto is_by_it = [&](const Walker& walker) { return walker.member.appears.distance_to_xz(fire.place) < g_far_manners->fire_circle; };
    const bool has_people = std::ranges::any_of(m_squads.all(), [&](const Squad& squad) {
        return squad.report.kind == Kind::Person && squad.rests() && std::ranges::any_of(squad.all(), is_by_it);
    });
    fire.burns = fire.rule.burns(has_people, !fire.has_roof && m_facts.rain_puts_out && m_facts.rain_puts_out(fire.place), since);
}

void FarStage::shine(const Fvector& at, const Fvector& way, const float share, const bool has_patch, const Fvector& eye)
{
    const FarFigureLights& lights = *g_far_figure_lights;
    const float ahead = lights.torch_ahead, patch = lights.torch_patch_ahead;
    const auto& [across, along] = lights.torch_patch;
    const Fvector lamp{at.x + way.x * ahead, at.y + lights.torch_height, at.z + way.z * ahead};
    const Fvector to_eye = Fvector().sub(eye, lamp);
    const float distance = std::max(to_eye.magnitude(), 1.f);
    m_lights.push_back({lamp, lights.torch_radius, Fvector().mul(lights.torch_color, share * facing(way.dotproduct(to_eye) / distance))});
    if (has_patch && distance < lights.patch_reach)
        m_lights.push_back({{at.x + way.x * patch, at.y + lights.torch_patch_height, at.z + way.z * patch}, 0,
            Fvector().mul(lights.torch_color, share * lights.torch_patch_bright), {way.z * across, 0, -way.x * across},
            {way.x * along, 0, way.z * along}});
}

void FarStage::light_up(const effects::Viewer& viewer)
{
    const FarFigureLights& lights = *g_far_figure_lights;
    const Fvector& eye = viewer.position;
    m_lights.clear();
    for (const Squad& squad : m_squads.all())
        if (squad.is_shown && !squad.report.is_online)
            for (const Walker& walker : squad.all())
                if (walker.is_placed && has_torch(squad, walker))
                    shine(walker.place, {-std::sin(walker.yaw), 0, std::cos(walker.yaw)}, 1, true, eye);

    for (size_t i = m_torches.size(); i--;)
    {
        Torch& torch = m_torches[i];
        if (const IGameObject* const object = g_pGameLevel->Objects.net_Find(torch.person))
        {
            torch.place = object->XFORM().c;
            torch.way = object->XFORM().k;
        }
        else if (m_now >= torch.held_until)
        {
            torch = m_torches.back();
            m_torches.pop_back();
            continue;
        }
        const float share = share_between(lights.torch_takes_over, eye.distance_to(torch.place));
        if (torch.is_lit && share > 0 && is_dark() && viewer.sees(box_of(box_round(torch.place, g_far_figures->man))))
            shine(torch.place, torch.way, share, false, eye);
    }

    for (u32 i = 0; i < m_fires.size(); ++i)
    {
        Fire& fire = m_fires[i];
        const float distance = eye.distance_to(fire.place), share = share_between(lights.fire_takes_over, distance);
        const Fbox box = box_round(fire.place, lights.fire_box);
        fire.sight.look(fire.burns && share > 0 && distance < reach() && viewer.sees(box_of(box)) && GEnv.Render->BoxMayBeSeen(box), m_now);
        const Fvector flames{fire.place.x, fire.place.y + lights.flames_height, fire.place.z};
        if (fire.sight.is_in_view && m_now - fire.sight.asked_at > g_far_figures->ask_again)
            m_rays.ask(of_fires | i, fire.sight, flames);
        if (!fire.sight.shows(m_now))
            continue;
        // It burns up and down and pales by day.
        const float moment = m_now * lights.flicker_rate;
        const u32 step = u32(moment);
        const float flicker = lights.flicker.x + lights.flicker.y * std::lerp(lot(fire.id, step), lot(fire.id, step + 1), moment - float(step));
        const float bright = share * flicker * (is_dark() ? 1.f : lights.by_day);
        m_lights.push_back({flames, lights.fire_radius, Fvector().mul(lights.fire_color, bright)});
        if (fire.real_for <= 0 && distance < lights.patch_reach && is_dark())
            m_lights.push_back({{fire.place.x, fire.place.y + lights.fire_patch_height, fire.place.z}, 0,
                Fvector().mul(lights.fire_color, bright * lights.fire_patch_bright), {lights.fire_patch, 0, 0}, {0, 0, lights.fire_patch}});
    }

    if (const u32 most = limits(ps_effects_quality).lights; m_lights.size() > most)
    {
        std::ranges::nth_element(m_lights, m_lights.begin() + most, {}, [&](const FarLight& light) { return eye.distance_to_sqr(light.place); });
        m_lights.resize(most);
    }
    if (std::exchange(m_has_shone, !m_lights.empty()) || m_has_shone)
        GEnv.Render->ShowFarLights(m_lights);
}
