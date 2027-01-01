// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "stdafx.h"
#include "CameraRig.h"

#include "Common/math/Damp.h"
#include "xrCore/Tuning.h"
#include "xrCore/_vector3d_ext.h"
#include "xrEngine/Accessibility.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/Effector.h"
#include "xrEngine/EffectorPP.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Render.h"

float psCamInert = 0.f;
float psCamSlideInert = 0.25f;

extern float ps_r__color_base_r;
extern float ps_r__color_base_g;
extern float ps_r__color_base_b;
extern float ps_r__color_add_r;
extern float ps_r__color_add_g;
extern float ps_r__color_add_b;

SPPInfo pp_identity;
SPPInfo pp_zero;

namespace
{
struct CameraChange
{
    float blend_half_life, longest_blend;
    float rest_half_life, longest_rest, widest_rest;
    float zoom_share;

    void Read(const Tuning::Section& in)
    {
        in(blend_half_life, "blend_half_life", EPS);
        in(longest_blend, "longest_blend");
        in(rest_half_life, "rest_half_life", EPS);
        in(longest_rest, "longest_rest");
        in(widest_rest, "widest_rest");
        in(zoom_share, "zoom_share", EPS, 1.f);
    }
};
const Tuning::Table<CameraChange> g_camera_change{"engine_camera_change"};

void make_neutral_pictures()
{
    pp_identity.blur = 0;
    pp_identity.gray = 0;
    pp_identity.duality.h = 0;
    pp_identity.duality.v = 0;
    pp_identity.noise.intensity = 0;
    pp_identity.noise.grain = 1.0f;
    pp_identity.noise.fps = 30;
    pp_identity.color_base.set(.5f, .5f, .5f);
    pp_identity.color_gray.set(.333f, .333f, .333f);
    pp_identity.color_add.set(0, 0, 0);

    pp_zero.blur = pp_zero.gray = pp_zero.duality.h = pp_zero.duality.v = 0.0f;
    pp_zero.noise.intensity = 0;
    pp_zero.noise.grain = 0.0f;
    pp_zero.noise.fps = 0.0f;
    pp_zero.color_base.set(0, 0, 0);
    pp_zero.color_gray.set(0, 0, 0);
    pp_zero.color_add.set(0, 0, 0);
}

void settle(Fvector& offset, Fvector& speed, float half_life, float seconds)
{
    Damp::settle(offset.x, speed.x, half_life, seconds);
    Damp::settle(offset.y, speed.y, half_life, seconds);
    Damp::settle(offset.z, speed.z, half_life, seconds);
}
} // namespace

void CameraRig::Rest::start(const CameraPose& target, const CameraPose& seen, float longest, float widest)
{
    *this = {};
    const CameraOffset way = offset_between(target, seen);
    if (way.move.magnitude() < longest && way.turn.magnitude() < widest)
        offset = way;
}

void CameraRig::Rest::settle(float half_life, float seconds)
{
    ::settle(offset.move, speed.move, half_life, seconds);
    ::settle(offset.turn, speed.turn, half_life, seconds);
}

void CameraRig::Moved::show(const CameraPose& camera, CameraPose& view, bool effect_is_lost)
{
    if (effect_is_lost)
    {
        CameraPose before = camera;
        before.step(seen);
        rest.start(view, before, g_camera_change->longest_rest, deg2rad(g_camera_change->widest_rest));
    }
    else
        rest.settle(g_camera_change->rest_half_life, Device.fTimeDelta);
    view.step(rest.offset);
    seen = offset_between(camera, view);
}

CameraRig::CameraRig()
{
    make_neutral_pictures();
    m_picture = pp_identity;
}

CameraRig::~CameraRig()
{
    drop_effects();
    for (ViewEffect& slot : m_effects)
        xr_delete(slot.effect);
}

void CameraRig::drop_effects()
{
    VERIFY(!m_walks);
    std::erase_if(m_effects, [](ViewEffect& slot) {
        if (slot.effect->GetType() == cefDemo)
            return false;
        xr_delete(slot.effect);
        return true;
    });
    for (PictureEffect& slot : m_pictures)
    {
        if (slot.effect->FreeOnRemove())
            xr_delete(slot.effect);
    }
    m_pictures.clear();
    m_head = m_arms = {};
    m_blend = {};
    m_source = nullptr;
}

void CameraRig::release(SBaseEffector* effect)
{
    if (!effect->m_on_b_remove_callback.empty())
        effect->m_on_b_remove_callback();
    xr_delete(effect);
}

void CameraRig::sweep()
{
    // A callback may add and remove others: the lists are read afresh after each.
    while (!m_walks && !m_swept)
    {
        m_swept = true;
        if (const auto it = std::ranges::find_if(m_effects, &ViewEffect::gone); it != m_effects.end())
        {
            m_swept = false;
            CEffectorCam* effect = it->effect;
            m_effects.erase(it);
            release(effect);
        }
        else if (const auto pic = std::ranges::find_if(m_pictures, &PictureEffect::gone); pic != m_pictures.end())
        {
            m_swept = false;
            CEffectorPP* effect = pic->effect;
            m_pictures.erase(pic);
            if (effect->FreeOnRemove())
                release(effect);
        }
    }
}

// ---- the lists

CEffectorCam* CameraRig::GetCamEffector(ECamEffectorType type) const
{
    for (const ViewEffect& slot : m_effects)
    {
        if (!slot.gone && slot.effect->GetType() == type)
            return slot.effect;
    }
    return nullptr;
}

void CameraRig::leave(ViewEffect& slot)
{
    slot.gone = true;
    m_swept = false;
    m_head_lost |= !slot.effect->AbsolutePositioning();
}

void CameraRig::leave(PictureEffect& slot)
{
    slot.gone = true;
    m_swept = false;
}

CEffectorCam* CameraRig::AddCamEffector(CEffectorCam* effect)
{
    const ECamEffectorType type = effect->GetType();
    m_effects.push_back({ effect, false });
    for (ViewEffect& slot : m_effects)
    {
        if (!slot.gone && slot.effect != effect && slot.effect->GetType() == type)
            leave(slot);
    }
    sweep();
    return effect;
}

void CameraRig::RemoveCamEffector(ECamEffectorType type)
{
    for (ViewEffect& slot : m_effects)
    {
        if (!slot.gone && slot.effect->GetType() == type)
            leave(slot);
    }
    sweep();
}

ECamEffectorType CameraRig::RequestCamEffectorId() const
{
    int number = effCustomEffectorStartID;
    while (GetCamEffector(ECamEffectorType(number)))
        ++number;
    return ECamEffectorType(number);
}

CEffectorPP* CameraRig::GetPPEffector(EEffectorPPType type) const
{
    for (const PictureEffect& slot : m_pictures)
    {
        if (!slot.gone && slot.effect->Type() == type)
            return slot.effect;
    }
    return nullptr;
}

CEffectorPP* CameraRig::AddPPEffector(CEffectorPP* effect)
{
    const EEffectorPPType type = effect->Type();
    // One that runs keeps its place, however often its owner starts it.
    if (!std::ranges::any_of(m_pictures, [effect](const PictureEffect& slot) { return !slot.gone && slot.effect == effect; }))
        m_pictures.push_back({ effect, false });
    for (PictureEffect& slot : m_pictures)
    {
        if (!slot.gone && slot.effect != effect && slot.effect->Type() == type)
            leave(slot);
    }
    sweep();
    return effect;
}

void CameraRig::RemovePPEffector(EEffectorPPType type)
{
    for (PictureEffect& slot : m_pictures)
    {
        if (!slot.gone && slot.effect->Type() == type)
            leave(slot);
    }
    sweep();
}

EEffectorPPType CameraRig::RequestPPEffectorId() const
{
    int number = effCustomEffectorStartID;
    while (GetPPEffector(EEffectorPPType(number)))
        ++number;
    return EEffectorPPType(number);
}

// ---- the layers

void CameraRig::take_camera(const CameraPose& pose, const void* camera, Rigid rigid)
{
    const float seconds = Device.fTimeDelta;
    CameraPose next = pose;

    // Where the view was before its effects, and the field of view they left it with.
    if (m_source)
    {
        const float left = Damp::left_of_share(g_camera_change->zoom_share, seconds);
        next.fov = Damp::follow(m_pose.fov, pose.fov, left);
        next.far_plane = Damp::follow(m_pose.far_plane, pose.far_plane, left);
    }
    if (m_source == camera && rigid != Rigid::Everything && psCamInert > 0.f)
    {
        CameraPose late = m_camera;
        late.approach(pose, 1.f - Damp::left_of_share(std::min(psCamInert, 1.f), seconds));
        next.rotation = late.rotation;
        if (rigid == Rigid::Nothing)
            next.position = late.position;
    }

    if (m_source && m_source != camera)
    {
        CameraPose seen = m_camera;
        seen.step(m_blend.offset);
        m_blend.start(pose, seen, g_camera_change->longest_blend, PI_MUL_2);
    }
    m_source = camera;
    m_camera = next;
    m_blend.settle(g_camera_change->blend_half_life, seconds);
}

void CameraRig::run(size_t number, CameraPose& view, CameraPose& hands)
{
    if (m_effects[number].gone)
        return;

    CEffectorCam* effect = m_effects[number].effect;
    const CameraPose before = view;
    const bool goes_on = effect->Valid() && effect->ProcessCam(view);
    if (!goes_on)
    {
        view = before;
        if (effect->AllowProcessingIfInvalid())
            effect->ProcessIfInvalid(view);
    }

    // What owns the view or the matrices is no movement of the head.
    if (const float strength = effect->Strength(); strength < 1.f && effect->GetType() != cefDemo && !effect->AbsolutePositioning())
    {
        const CameraPose whole = view;
        view.position = before.position;
        view.rotation = before.rotation;
        view.approach(whole, strength);
    }

    if (effect->GetHudAffect())
        hands.carry(before, view);

    // (The effect may have added others: the slot is found again.)
    if (!goes_on && !m_effects[number].gone)
        leave(m_effects[number]);
}

void CameraRig::run_effects(const CameraPose& camera, ViewOf whose)
{
    ++m_walks;
    // One that is added meanwhile begins with the next frame.
    const size_t count = m_effects.size();
    const auto kind = [&](size_t number) {
        CEffectorCam* effect = m_effects[number].effect;
        return effect->GetType() == cefDemo ? Layer::Demo : effect->AbsolutePositioning() ? Layer::Scene : Layer::Head;
    };

    CameraPose head = camera, arms = camera;
    for (size_t i = count; i-- > 0;)
    {
        if (kind(i) == Layer::Head)
            run(i, head, arms);
    }
    m_head.show(camera, head, m_head_lost);
    m_arms.show(camera, arms, m_head_lost);
    m_head_lost = false;

    const bool own = whose == ViewOf::PlayersEyes;
    m_pose = own ? head : camera;
    m_hands = own ? arms : camera;

    CameraPose unseen = camera, unseen_arms = camera;
    const bool scene_shows = whose != ViewOf::Another;
    m_scene = false;
    for (size_t i = 0; i < count; ++i)
    {
        if (m_effects[i].gone || kind(i) != Layer::Scene)
            continue;
        m_scene = scene_shows;
        run(i, scene_shows ? m_pose : unseen, scene_shows ? m_hands : unseen_arms);
    }
    --m_walks;
}

bool CameraRig::run_demo(CameraPose& view, bool& device_is_set)
{
    for (size_t i = 0; i < m_effects.size(); ++i)
    {
        if (m_effects[i].gone || m_effects[i].effect->GetType() != cefDemo)
            continue;
        ++m_walks;
        CameraPose hands = view;
        run(i, view, hands);
        device_is_set = m_effects[i].effect->SetsDevice();
        --m_walks;
        // The frame it ends in is the player's again.
        if (!m_effects[i].gone)
            return true;
    }
    return false;
}

// The effects on the picture with a share of them left. How dark it is stays: a script hides behind the dark what is not to
// be seen, and nobody is hurt by it.
static SPPInfo calmed(const SPPInfo& whole, float share)
{
    SPPInfo from = pp_identity;
    const float usual = std::max({ from.color_base.r, from.color_base.g, from.color_base.b, EPS_S });
    const float dark = clampr(std::max({ whole.color_base.r, whole.color_base.g, whole.color_base.b }) / usual, 0.f, 1.f);
    from.color_base.set(from.color_base.r * dark, from.color_base.g * dark, from.color_base.b * dark);
    from.color_add.set(std::min(from.color_add.r, whole.color_add.r), std::min(from.color_add.g, whole.color_add.g),
        std::min(from.color_add.b, whole.color_add.b));

    SPPInfo left = pp_zero;
    left.lerp(from, whole, share);
    left.noise.intensity = whole.noise.intensity * share;
    return left;
}

void CameraRig::run_picture()
{
    pp_identity.color_base.set(ps_r__color_base_r, ps_r__color_base_g, ps_r__color_base_b);
    pp_identity.color_gray.set(.333f, .333f, .333f);
    pp_identity.color_add.set(ps_r__color_add_r, ps_r__color_add_g, ps_r__color_add_b);

    m_picture = pp_identity;
    bool any = false, alone = false;
    ++m_walks;
    for (size_t i = m_pictures.size(); i-- > 0;)
    {
        if (m_pictures[i].gone)
            continue;
        CEffectorPP* effect = m_pictures[i].effect;
        SPPInfo own = pp_zero;
        if (!effect->Valid() || !effect->Process(own))
        {
            leave(m_pictures[i]);
            continue;
        }
        any = true;
        if (!alone)
        {
            m_picture.add(own);
            m_picture.sub(pp_identity);
            m_picture.validate("in cycle");
        }
        // One that does not lie over the others takes their place.
        if (!effect->bOverlap)
        {
            alone = true;
            m_picture = own;
        }
    }
    --m_walks;

    if (any)
    {
        if (g_accessibility.screen_effects < 1.f)
            m_picture = calmed(m_picture, g_accessibility.screen_effects);
        m_picture.normalize();
    }
    if (!positive(m_picture.noise.grain))
        m_picture.noise.grain = pp_identity.noise.grain;
    m_picture.validate("after applying pp");
}

// ---- the frame

void CameraRig::update(const CCameraBase& camera, ViewOf whose)
{
    CameraPose pose = camera.pose;
    pose.far_plane = xray::weather::FarPlane();
    const bool turns_at_once = camera.m_Flags.test(CCameraBase::flDirectionRigid);
    const bool stands_at_once = camera.m_Flags.test(CCameraBase::flPositionRigid);
    update(pose, &camera, whose,
        !stands_at_once ? Rigid::Nothing : turns_at_once ? Rigid::Everything : Rigid::Place);
}

void CameraRig::update(const CameraPose& pose, const void* camera, ViewOf whose, Rigid rigid)
{
    CameraPose now = pose;
    now.aspect *= Device.fHeight_2 / Device.fWidth_2;
    take_camera(now, camera, rigid);

    CameraPose camera_view = m_camera;
    camera_view.step(m_blend.offset);
    run_effects(camera_view, whose);
    run_picture();

    CameraPose demo_view = m_camera;
    bool device_is_set = false;
    if (run_demo(demo_view, device_is_set))
    {
        if (!device_is_set)
            show(demo_view, pp_identity);
    }
    else
        show(m_pose, whose == ViewOf::PlayersEyes || m_scene ? m_picture : pp_identity);

    sweep();
}

void CameraRig::Look(const CameraPose& view) { show(view, pp_identity); }

void CameraRig::show(const CameraPose& view, SPPInfo picture)
{
    const Fmatrix frame = view.matrix();
    Device.mView.build_camera_dir(frame.c, frame.k, frame.j);
    Device.vCameraPosition.set(frame.c);
    Device.vCameraDirection.set(frame.k);
    Device.vCameraTop.set(frame.j);
    Device.vCameraRight.set(frame.i);

    Device.fFOV = view.fov;
    Device.fASPECT = view.aspect;
    Device.mProject.build_projection(deg2rad(view.fov), view.aspect, view.near_plane, view.far_plane);

    if (g_pGamePersistent && g_pGamePersistent->m_pMainMenu->IsActive())
    {
        ResetPP();
        return;
    }
    clamp(picture.noise.grain, EPS_L, 1000.0f);
    picture.validate("apply device");
    GEnv.Render->SetPostProcessParams(picture);
}

void CameraRig::ResetPP()
{
    SPPInfo params = pp_identity;
    params.cm_influence = 0.0f;
    params.cm_interpolate = 1.0f;
    params.cm_tex1 = "";
    params.cm_tex2 = "";
    GEnv.Render->SetPostProcessParams(params);
}
