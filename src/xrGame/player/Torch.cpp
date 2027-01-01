#include "StdAfx.h"
#include "item/Torch.h"
#include "level/da_ai.h"
#include "player/Actor.h"
#include "xrEngine/LightAnimLibrary.h"
#include "xrPhysics/PhysicsShell.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "xrSound/SoundTypes.h"

#include "object/Level.h"
#include "Include/xrRender/Kinematics.h"
#include "xrEngine/CameraBase.h"
#include "xrEngine/xr_collide_form.h"
#include "item/Inventory.h"

#include "item/ActorEffector.h"
#include "player/EffectorBobbing.h"
#include "player/BeamMotion.h"
#include "item/CustomOutfit.h"
#include "item/ActorHelmet.h"
#include "xrCommon/xr_hash_map.h"
#include "base/actor_defs.h"
#include "item/attachable_item.h"
#include "item/attachment_owner.h"
#include "item/CameraEffector.h"
#include "item/inventory_item.h"
#include "item/InventoryOwner.h"
#include "object/PhysicsShellHolder.h"
#include "player/PlayerMovement.h"
#include "xrEngine/EffectorPP.h"
#include "base/inventory_space.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_Abstract.h"
#include "xrCore/Tuning.h"

constexpr pcstr TORCH_DEFINITION = "torch_definition";

namespace
{
// configs\engine\hand_lamp.ltx
struct HandLampData
{
    Fvector offset, second_offset, glow_offset;
    float catches_up, catches_up_least, behind_at_most, gait_change, exact_to;

    void Read(const Tuning::Section& in)
    {
        in(offset, "offset");
        in(second_offset, "second_offset");
        in(glow_offset, "glow_offset");
        in(catches_up, "catches_up");
        in(catches_up_least, "catches_up_least", 0.f);
        in(behind_at_most, "behind_at_most", 0.1f);
        in(gait_change, "gait_change", EPS);
        in(exact_to, "exact_to");
    }
};
const Tuning::Table<HandLampData> g_hand_lamp{"engine_hand_lamp"};

struct TorchExtendedConfig
{
    Fvector omniOffset{g_hand_lamp->glow_offset};
    Fvector torch2Offset{g_hand_lamp->second_offset};
    float inertionSpeedMin{g_hand_lamp->catches_up_least};
    float inertionSpeedMax{};
    bool hasInertionSpeedMax{};
    BeamMotion beam;
};

// Keep opt-in 1.0 tuning out of CTorch's native layout.
xr_flat_hash_map<const CTorch*, TorchExtendedConfig> torchExtendedConfigs;

TorchExtendedConfig& torch_extended_config(const CTorch* torch)
{
    return torchExtendedConfigs.try_emplace(torch).first->second;
}

// The night vision of what he wears: of the helmet, else of the suit, else of the device in its own slot.
shared_str worn_night_vision(const CInventory& inventory)
{
    if (const auto* const helmet = smart_cast<const CHelmet*>(inventory.ItemFromSlot(HELMET_SLOT));
        helmet && helmet->m_NightVisionSect.size())
        return helmet->m_NightVisionSect;
    if (const auto* const outfit = smart_cast<const CCustomOutfit*>(inventory.ItemFromSlot(OUTFIT_SLOT));
        outfit && outfit->m_NightVisionSect.size())
        return outfit->m_NightVisionSect;
    const auto* const device = smart_cast<const CTorch*>(inventory.ItemFromSlot(NVD_SLOT));
    return device ? device->NightVisionSection() : shared_str{};
}
}

// Does an NPC's torch cast a shadow. 0 = no (default), 1 = stock behaviour.
//
// The big flat black wedge crawling over the ground at night IS the NPC's shadow - from his
// own torch. The actor's lamp is pushed forward by an offset, but an NPC's is placed EXACTLY
// in the guide bone (LightPlace), inside the chest.
// The shadow map's near plane is 10 cm and the whole torso lands in the map. The shadow is
// also pointless there by construction - an NPC never blocks his own chest-mounted light,
// and walls are already bounded by the stencil volume shared by all lamps. Turning it off
// additionally saves a full scene pass per lamp-carrying NPC - a camp holds a dozen.
int ps_r__npc_torch_shadow = 0;

CTorch::CTorch()
    : fBrightness(1.f), lanim(nullptr), guid_bone(BI_NONE),
      m_delta_h(0),
      m_torch_inertion(g_hand_lamp->catches_up),
      m_bNightVisionEnabled(false), m_bNightVisionOn(false), m_night_vision(nullptr)
{
    m_torch_offset = g_hand_lamp->offset;
    m_torch_color.set(0.f, 0.f, 0.f, 0.f);
    m_torch2_color.set(0.f, 0.f, 0.f, 0.f);

    using Stand = LightFixture::Stand;
    m_light.create(IRender_Light::SPOT).set_shadow(true);
    m_light.follow(Stand::Of<&CTorch::LightPlace>(this));
    m_second_light.create(IRender_Light::SPOT).set_shadow(true);
    m_second_light.follow(Stand::Of<&CTorch::SecondLightPlace>(this));
    m_glow.create(IRender_Light::POINT).set_shadow(false);
    m_glow.follow(Stand::Of<&CTorch::GlowPlace>(this));
}

CTorch::~CTorch()
{
    torchExtendedConfigs.erase(this);
    xr_delete(m_night_vision);
}

inline bool CTorch::can_use_dynamic_lights()
{
    if (!H_Parent())
        return (true);

    CInventoryOwner* owner = smart_cast<CInventoryOwner*>(H_Parent());
    if (!owner)
        return (true);

    return (owner->can_use_dynamic_lights());
}

void CTorch::Load(LPCSTR section)
{
    inherited::Load(section);
    light_trace_bone = pSettings->r_string(section, "light_trace_bone");
    m_torch_offset = READ_IF_EXISTS(pSettings, r_fvector3, section, "torch_offset", g_hand_lamp->offset);

    TorchExtendedConfig& config = torch_extended_config(this);
    config.omniOffset = READ_IF_EXISTS(pSettings, r_fvector3, section, "omni_offset", g_hand_lamp->glow_offset);
    config.inertionSpeedMin = _max(
        0.f, READ_IF_EXISTS(pSettings, r_float, section, "torch_inertion_speed_min", g_hand_lamp->catches_up_least));
    config.hasInertionSpeedMax = pSettings->line_exist(section, "torch_inertion_speed_max");
    if (config.hasInertionSpeedMax)
    {
        config.inertionSpeedMax = _max(
            config.inertionSpeedMin, pSettings->r_float(section, "torch_inertion_speed_max"));
    }
    config.beam.Load(*pSettings, section);

    m_NightVisionSect = pSettings->read_if_exists<pcstr>(section, "nightvision_sect", "");
    m_bNightVisionEnabled = m_NightVisionSect.size() || pSettings->r_bool(section, "night_vision");

    if (pSettings->line_exist(section, "snd_turn_on"))
        m_sounds.LoadSound(section, "snd_turn_on", "sndTurnOn", false, SOUND_TYPE_ITEM_USING);
    if (pSettings->line_exist(section, "snd_turn_off"))
        m_sounds.LoadSound(section, "snd_turn_off", "sndTurnOff", false, SOUND_TYPE_ITEM_USING);
}

void CTorch::SwitchNightVision()
{
    SwitchNightVision(!GetNightVisionStatus());
}

void CTorch::SwitchNightVision(bool vision_on, bool use_sounds)
{
    if (!m_bNightVisionEnabled)
        return;

    m_bNightVisionOn = vision_on;
    m_vision_covered = false;

    CActor* pA = smart_cast<CActor*>(H_Parent());
    if (!pA)
    {
        return;
    }
    if (!m_night_vision)
        m_night_vision = xr_new<CNightVisionEffector>(cNameSect());

    LPCSTR disabled_names = pSettings->read_if_exists<pcstr>(cNameSect(), "disabled_maps", "");
    pcstr curr_map = Level().name().c_str();
    u32 cnt = _GetItemCount(disabled_names);
    bool b_allow = true;
    string512 tmp;
    for (u32 i = 0; i < cnt; ++i)
    {
        _GetItem(disabled_names, i, tmp);
        if (0 == xr_stricmp(tmp, curr_map))
        {
            b_allow = false;
            break;
        }
    }

    const shared_str vision = worn_night_vision(pA->inventory());
    if (vision.size() && !b_allow)
    {
        m_night_vision->OnDisabled(pA, use_sounds);
        return;
    }

    bool bIsActiveNow = m_night_vision->IsActive();

    if (m_bNightVisionOn)
    {
        if (!bIsActiveNow)
        {
            if (vision.size())
            {
                m_night_vision->Start(vision, pA, use_sounds);
                return;
            }
            m_bNightVisionOn = false; // nothing he wears has a vision
        }
    }
    else
    {
        if (bIsActiveNow)
        {
            m_night_vision->Stop(100000.0f, use_sounds);
        }
    }
}

void CTorch::CoverNightVision(u16 sight)
{
    SwitchNightVision(false, false);
    m_bNightVisionOn = m_vision_covered = true;
    m_covering_sight = sight;
}

void CTorch::UncoverNightVision(u16 sight)
{
    if (m_covering_sight != sight)
        return;
    m_covering_sight = u16(-1);
    if (!m_bNightVisionOn)
        return;
    SwitchNightVision(true, false);
    if (m_night_vision && m_night_vision->IsActive())
        m_night_vision->PlaySounds(CNightVisionEffector::eIdleSound);
}

void CTorch::Switch()
{
    Switch(!m_lamp_on);
}

// Brings the lights, the bone of the lit bulb and whoever watches for lamps into the state the switches are in.
void CTorch::ShowLamps()
{
    const bool light_on = IsOn();
    AimAnew();
    da_ai_sense_on_torch(*this, light_on);

    if (light_trace_bone.c_str())
    {
        IKinematics* visual = smart_cast<IKinematics*>(Visual());
        VERIFY(visual);
        visual->LL_SetBoneVisible(visual->LL_BoneID(light_trace_bone), light_on, TRUE);
        visual->CalculateBones(TRUE);
    }

    const bool allowed = can_use_dynamic_lights();
    const bool of_actor = !!smart_cast<CActor*>(H_Parent());
    const bool lamp = m_lamp_on && allowed;
    const bool headlamp = m_headlamp_on && !m_headlamp_dark && allowed;
    m_light.set(lamp);
    // The torch of a stalker has no second beam.
    m_second_light.set(headlamp && (!H_Parent() || of_actor));
    m_glow.set(headlamp || (lamp && !of_actor));
}

void CTorch::Switch(bool light_on)
{
    m_lamp_on = light_on;
    m_headlamp_last = false;
    ShowLamps();
}

void CTorch::Switch2(bool light_on)
{
    m_headlamp_on = light_on;
    m_headlamp_dark = false;
    m_headlamp_last = true;
    ShowLamps();
}

void CTorch::SetHeadlampDark(bool dark)
{
    if (std::exchange(m_headlamp_dark, dark) != dark)
        ShowLamps();
}

// The torch leaves its owner or dies.
void CTorch::TurnOff()
{
    m_lamp_on = m_headlamp_on = m_headlamp_dark = false;
    ShowLamps();
}

bool CTorch::Shines() const
{
    return (m_lamp_on && m_light.can_be_seen()) || (m_headlamp_on && m_second_light.can_be_seen());
}

void CTorch::SetTorchSpot(bool spot)
{
    m_light.main.render->set_type(spot ? IRender_Light::SPOT : IRender_Light::POINT);
}

void CTorch::SetTorchRadius(float value)
{
    m_light.main.render->set_cone(deg2rad(value));
}

void CTorch::SetTorchRange(float value)
{
    m_light.set_range(value);
}

void CTorch::SetTorchInertion(float value)
{
    m_torch_inertion = value;
}

void CTorch::SetTorchColorR(float value)
{
    m_torch_color.r = value;
    ApplyColor();
}

void CTorch::SetTorchColorG(float value)
{
    m_torch_color.g = value;
    ApplyColor();
}

void CTorch::SetTorchColorB(float value)
{
    m_torch_color.b = value;
    ApplyColor();
}

void CTorch::SetTorchColorA(float value)
{
    m_torch_color.a = value;
    ApplyColor();
}

void CTorch::SetTorchOffsetX(float value)
{
    m_torch_offset.x = value;
}

void CTorch::SetTorchOffsetY(float value)
{
    m_torch_offset.y = value;
}

void CTorch::SetTorchOffsetZ(float value)
{
    m_torch_offset.z = value;
}

// The colours a script names wait while a colour track runs the first beam and the glow.
void CTorch::ApplyColor()
{
    if (!lanim)
        m_light.set_color(m_torch_color);
}

void CTorch::ApplySecondColor()
{
    m_second_light.set_color(m_torch2_color);
    if (!lanim)
        m_glow.set_color(m_torch2_color);
}

void CTorch::SetTorchAnimation(LPCSTR value)
{
    const CLAItem* animation = LALib.FindItem(value);
    if (animation)
    {
        m_light.set_color(animation, fBrightness);
        m_glow.set_color(animation, fBrightness);
    }
    else if (lanim)
    {
        m_light.hold_color();
        m_glow.hold_color();
    }
    lanim = animation;
}

void CTorch::SetTorchTexture(LPCSTR value)
{
    m_light.main.render->set_texture(value);
}

void CTorch::SetTorch2Radius(float value)
{
    m_second_light.main.render->set_cone(deg2rad(value));
}

void CTorch::SetTorch2Range(float value)
{
    m_second_light.set_range(value);
}

void CTorch::SetTorch2ColorR(float value)
{
    m_torch2_color.r = value;
    ApplySecondColor();
}

void CTorch::SetTorch2ColorG(float value)
{
    m_torch2_color.g = value;
    ApplySecondColor();
}

void CTorch::SetTorch2ColorB(float value)
{
    m_torch2_color.b = value;
    ApplySecondColor();
}

void CTorch::SetTorch2ColorA(float value)
{
    m_torch2_color.a = value;
    ApplySecondColor();
}

void CTorch::SetTorch2OffsetX(float value)
{
    torch_extended_config(this).torch2Offset.x = value;
}

void CTorch::SetTorch2OffsetY(float value)
{
    torch_extended_config(this).torch2Offset.y = value;
}

void CTorch::SetTorch2OffsetZ(float value)
{
    torch_extended_config(this).torch2Offset.z = value;
}

bool CTorch::net_Spawn(CSE_Abstract* DC)
{
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeItemTorch* torch = smart_cast<CSE_ALifeItemTorch*>(e);
    R_ASSERT(torch);
    cNameVisual_set(torch->get_visual());

    R_ASSERT(!GetCForm());
    R_ASSERT(smart_cast<IKinematics*>(Visual()));
    CForm = xr_new<CCF_Skeleton>(this);

    if (!inherited::net_Spawn(DC))
        return (FALSE);

    IKinematics* K = smart_cast<IKinematics*>(Visual());
    CInifile* pUserData = K->LL_UserData();
    R_ASSERT3(pUserData, "Empty Torch user data!", torch->get_visual());
    lanim = LALib.FindItem(pUserData->r_string(TORCH_DEFINITION, "color_animator"));
    guid_bone = K->LL_BoneID(pUserData->r_string(TORCH_DEFINITION, "guide_bone"));
    VERIFY(guid_bone != BI_NONE);

    Fcolor clr = pUserData->r_fcolor(TORCH_DEFINITION, "color_r2");
    fBrightness = clr.intensity();
    float range = pUserData->r_float(TORCH_DEFINITION, "range_r2");
    m_torch_color = clr;
    m_light.set_range(range);
    m_second_light.set_color(clr);
    m_second_light.set_range(range);
    IRender_Light& light = *m_light.main.render;
    IRender_Light& second_light = *m_second_light.main.render;

    const bool useVolumetric = pUserData->read_if_exists<bool>(TORCH_DEFINITION, "volumetric_enabled", false);
    light.set_volumetric(useVolumetric);
    if (useVolumetric)
    {
        float volQuality = pUserData->read_if_exists<float>(TORCH_DEFINITION, "volumetric_quality", 1.f);
        clamp(volQuality, 0.f, 1.f);
        light.set_volumetric_quality(volQuality);

        float volIntensity = pUserData->read_if_exists<float>(TORCH_DEFINITION, "volumetric_intensity", 1.f);
        clamp(volIntensity, 0.f, 10.f);
        light.set_volumetric_intensity(volIntensity);

        float volDistance = pUserData->read_if_exists<float>(TORCH_DEFINITION, "volumetric_distance", 1.f);
        clamp(volDistance, 0.f, 1.f);
        light.set_volumetric_distance(volDistance);
    }

    Fcolor clr_o = pUserData->r_fcolor(TORCH_DEFINITION, "omni_color_r2");
    float range_o = pUserData->r_float(TORCH_DEFINITION, "omni_range_r2");
    m_glow.set_range(range_o);
    if (lanim)
    {
        m_light.set_color(lanim, fBrightness);
        m_glow.set_color(lanim, fBrightness);
    }
    else
    {
        m_light.set_color(clr);
        m_glow.set_color(clr_o);
    }

    light.set_cone(deg2rad(pUserData->r_float(TORCH_DEFINITION, "spot_angle")));
    light.set_texture(pUserData->r_string(TORCH_DEFINITION, "spot_texture"));
    second_light.set_cone(deg2rad(pUserData->r_float(TORCH_DEFINITION, "spot_angle")));
    second_light.set_texture(pUserData->r_string(TORCH_DEFINITION, "spot_texture"));

    //включить/выключить фонарик
    Switch(torch->m_active);
    VERIFY(!torch->m_active || (torch->ID_Parent != 0xffff));

    if (torch->ID_Parent == 0)
        SwitchNightVision(torch->m_nightvision_active, false);

    m_delta_h = fis_zero(m_torch_offset.x) ?
        0.f :
        PI_DIV_2 - atan((range * 0.5f) / _abs(m_torch_offset.x));

    return (TRUE);
}

void CTorch::net_Destroy()
{
    TurnOff();
    SwitchNightVision(false);

    inherited::net_Destroy();
}

void CTorch::OnH_A_Chield()
{
    inherited::OnH_A_Chield();
}

void CTorch::OnH_B_Independent(bool just_before_destroy)
{
    inherited::OnH_B_Independent(just_before_destroy);

    TurnOff();
    SwitchNightVision(false);

    m_sounds.StopAllSounds();
}

void CTorch::OnMoveToRuck(const SInvItemPlace& prev)
{
    inherited::OnMoveToRuck(prev);
    if (prev.type != eItemPlaceSlot)
        return;

    TurnOff();
    SwitchNightVision(false);
}

Fvector2 CTorch::UpdateBeam(CActor& actor, const Fvector2& look)
{
    const TorchExtendedConfig& config = torch_extended_config(this);
    const ::BeamMotion& motion = config.beam;

    const Fvector2 turn = {
        angle_difference_signed(look.x, m_beam.look.x), angle_difference_signed(look.y, m_beam.look.y) };
    m_beam.look = look;
    // A switch may ask for the beam once more in a frame it has moved in.
    const float dt = std::exchange(m_beam.frame, Device.dwFrame) != Device.dwFrame ? Device.fTimeDelta : 0.f;
    if (dt > EPS_S)
    {
        // How fast the beam catches up, 1/s: what the speeds of the keys give at the widest lag.
        const float speedMax = config.hasInertionSpeedMax ?
            config.inertionSpeedMax : _max(config.inertionSpeedMin, m_torch_inertion + config.inertionSpeedMin);
        const float rate = _max(motion.lag_rate_min,
            (speedMax - config.inertionSpeedMin) / deg2rad(g_hand_lamp->behind_at_most) + config.inertionSpeedMin / motion.lag_limit);

        // A steady turn holds the beam behind the look by the turn's speed over the rate, up to the limit.
        const float speed = turn.magnitude() / dt;
        const float lag = speed > EPS_S ? motion.lag_limit * std::tanh(speed / (rate * motion.lag_limit)) / (speed * dt) : 0.f;

        const u32 state = actor.MovingState();
        const bool landing = state & (ACTOR_DEFS::mcLanding | ACTOR_DEFS::mcLanding2);
        if (landing && !m_beam.landing)
        {
            // A push takes a spring of this damping half of the push's speed over its rate away.
            const float dip = state & ACTOR_DEFS::mcLanding2 ? motion.landing_dip_hard : motion.landing_dip;
            m_beam.velocity.y -= 2.f * motion.spring * dip;
        }
        m_beam.landing = landing;

        // The spring's exact step: the same motion at any frame rate.
        const float swing = motion.spring * std::sqrt(1.f - motion.damping * motion.damping);
        const float fade = std::exp(-motion.damping * motion.spring * dt);
        const float c = _cos(swing * dt), s = _sin(swing * dt) / swing;
        const auto spring = [&](float& offset, float& velocity, float rest)
        {
            const float x = offset - rest, v = velocity;
            offset = rest + fade * (x * c + (v + motion.damping * motion.spring * x) * s);
            velocity = fade * (v * c - (motion.damping * v + motion.spring * x) * motion.spring * s);
        };
        spring(m_beam.offset.x, m_beam.velocity.x, -turn.x * lag);
        spring(m_beam.offset.y, m_beam.velocity.y, -turn.y * lag);

        const float run = isActorAccelerated(state, actor.IsZoomAimingMode()) ? 1.f : 0.f;
        m_beam.run += (run - m_beam.run) * (1.f - std::exp(-dt / g_hand_lamp->gait_change));
        m_beam.breath = std::fmod(m_beam.breath + motion.breath_speed * dt, PI_MUL_4);
    }

    Fvector2 beam = { look.x + m_beam.offset.x + motion.breath_heading * _sin(m_beam.breath * 0.5f),
        look.y + m_beam.offset.y + motion.breath_pitch * _sin(m_beam.breath) };
    // Side to side once a stride, down with every foot. The actor has no bobbing in a vehicle.
    if (const auto* bobbing = static_cast<CEffectorBobbing*>(actor.Cameras().GetCamEffector(eCEBobbing)))
    {
        const float sway = bobbing->StepAmplitude() * (motion.sway_walk + (motion.sway_run - motion.sway_walk) * m_beam.run);
        beam.x += sway * _sin(bobbing->StepPhase());
        beam.y -= sway * motion.sway_up * _cos(bobbing->StepPhase() * 2.f);
    }
    return beam;
}

void CTorch::UpdateCL()
{
    inherited::UpdateCL();

    // Only the light in the actor's hands bypasses the local shadow budget: with a small
    // budget the slot would go to the nearest wall lamp and the hand light would shine
    // through walls. NPC and dropped torches compete like any other light. Refreshed every
    // frame because ownership changes on pickup/drop.
    const bool actorOwned = !!smart_cast<CActor*>(H_Parent());
    m_light.main.render->set_never_demote(actorOwned);
    m_second_light.main.render->set_never_demote(actorOwned);
    m_glow.main.render->set_never_demote(actorOwned);

    // Only the STALKER's torch loses its shadow (see ps_r__npc_torch_shadow); the actor's
    // and a dropped torch shadow as before. Refreshed every frame with ownership.
    const bool npcOwned = H_Parent() && !actorOwned;
    m_light.main.render->set_shadow(!npcOwned || 0 != ps_r__npc_torch_shadow);

    if (!IsOn())
        return;

    if (actorOwned)
    {
        DrainCondition(Device.fTimeDelta);
        if (GetCondition() <= 0.f)
        {
            TurnOff();
            return;
        }
    }
    else if (!H_Parent() && getVisible() && m_pPhysicsShell)
    {
        TurnOff();
        return;
    }
    AimAnew();
}

void CTorch::AimAnew()
{
    m_aim_is_due = true;
    // The actor's bones follow his look, and what was posed of him in this frame may have seen the one before.
    if (CActor* actor = smart_cast<CActor*>(H_Parent()))
    {
        if (IKinematics* model = smart_cast<IKinematics*>(actor->Visual()))
            model->CalculateBones_Invalidate();
    }
}

const CTorch::Aim& CTorch::TakeAim()
{
    if (!std::exchange(m_aim_is_due, false))
        return m_aim;

    IGameObject* carrier = H_Parent();
    CActor* actor = smart_cast<CActor*>(carrier);
    m_aim.of_actor = !!actor;
    if (!carrier || carrier->XFORM().c.distance_to_sqr(Device.vCameraPosition) < _sqr(g_hand_lamp->exact_to))
    {
        // The carrier's bones place the torch as they are computed.
        if (IKinematics* model = carrier ? smart_cast<IKinematics*>(carrier->Visual()) : nullptr)
            model->CalculateBones(TRUE);
        m_aim.lamp.mul_43(XFORM(), smart_cast<IKinematics*>(Visual())->LL_GetBoneInstance(guid_bone).mTransform);
    }
    else
    {
        // approximately the same
        m_aim.lamp = carrier->XFORM();
        carrier->Center(m_aim.lamp.c);
        m_aim.lamp.c.y += carrier->Radius() * 2.f / 3.f;
    }

    m_aim.beam = m_aim.lamp;
    if (actor)
    {
        const CCameraBase* camera = actor->active_cam() == eacLookAt ? actor->cam_Active() : actor->cam_FirstEye();
        const Fvector2 beam = UpdateBeam(*actor, { -camera->yaw, -camera->pitch });
        m_aim.beam.k.setHP(beam.x + m_delta_h, beam.y);
        Fvector::generate_orthonormal_basis_normalized(m_aim.beam.k, m_aim.beam.j, m_aim.beam.i);
    }
    return m_aim;
}

Fmatrix CTorch::PlaceAt(const Fvector& offset)
{
    const Aim& aim = TakeAim();
    Fmatrix place = aim.beam;
    aim.lamp.transform_tiny(place.c, offset);
    return place;
}

// A stalker's beams begin in the lamp itself.
Fmatrix CTorch::LightPlace()
{
    return PlaceAt(TakeAim().of_actor ? m_torch_offset : Fvector{});
}

Fmatrix CTorch::SecondLightPlace()
{
    return PlaceAt(TakeAim().of_actor ? torch_extended_config(this).torch2Offset : Fvector{});
}

Fmatrix CTorch::GlowPlace()
{
    return PlaceAt(torch_extended_config(this).omniOffset);
}

void CTorch::create_physic_shell() { CPhysicsShellHolder::create_physic_shell(); }
void CTorch::activate_physic_shell() { CPhysicsShellHolder::activate_physic_shell(); }
void CTorch::setup_physic_shell() { CPhysicsShellHolder::setup_physic_shell(); }
void CTorch::net_Export(NET_Packet& P)
{
    inherited::net_Export(P);

    // The first lamp: the one net_Spawn lights again.
    u8 F = 0;
    F |= (m_lamp_on ? eTorchActive : 0);
    F |= (GetNightVisionStatus() ? eNightVisionActive : 0);
    const CActor* pA = smart_cast<const CActor*>(H_Parent());
    if (pA)
    {
        if (pA->attached(this))
            F |= eAttached;
    }
    P.w_u8(F);
}

bool CTorch::can_be_attached() const
{
    const CActor* pA = smart_cast<const CActor*>(H_Parent());
    if (pA)
        return pA->inventory().InSlot(this);
    else
        return true;
}

void CTorch::afterDetach()
{
    inherited::afterDetach();
    TurnOff();
}

void CTorch::enable(bool value)
{
    inherited::enable(value);

    if (!enabled() && IsOn())
        TurnOff();
}

CNightVisionEffector::CNightVisionEffector(const shared_str& section)
{
    m_sounds.LoadSound(section.c_str(), "snd_night_vision_on", "NightVisionOnSnd", false, SOUND_TYPE_ITEM_USING);
    m_sounds.LoadSound(section.c_str(), "snd_night_vision_off", "NightVisionOffSnd", false, SOUND_TYPE_ITEM_USING);
    m_sounds.LoadSound(section.c_str(), "snd_night_vision_idle", "NightVisionIdleSnd", true, SOUND_TYPE_ITEM_USING);
    m_sounds.LoadSound(
        section.c_str(), "snd_night_vision_broken", "NightVisionBrokenSnd", false, SOUND_TYPE_ITEM_USING);
}

CEffectorPP* CNightVisionEffector::Shown() const
{
    IPlayer* const player = player_of(m_wearer.get());
    return player ? player->Cameras().GetPPEffector(EEffectorPPType(effNightvision)) : nullptr;
}

void CNightVisionEffector::Start(const shared_str& sect, IPlayer* const wearer, bool play_sound)
{
    m_wearer = wearer ? &wearer->body() : nullptr;
    if (!wearer)
        return;

    if (!IsActive())
        AddEffector(wearer->Cameras(), effNightvision, sect);

    if (play_sound)
    {
        PlaySounds(eStartSound);
        PlaySounds(eIdleSound);
    }
}

void CNightVisionEffector::Stop(const float factor, bool play_sound)
{
    m_sounds.StopSound("NightVisionOnSnd");
    m_sounds.StopSound("NightVisionIdleSnd");

    if (CEffectorPP* const shown = Shown())
    {
        shown->Stop(factor);
        if (play_sound)
            PlaySounds(eStopSound);
    }
}

bool CNightVisionEffector::IsActive() { return Shown(); }

void CNightVisionEffector::OnDisabled(IPlayer* const wearer, bool play_sound)
{
    m_wearer = wearer ? &wearer->body() : nullptr;
    m_sounds.StopSound("NightVisionOnSnd");
    m_sounds.StopSound("NightVisionIdleSnd");
    if (play_sound)
        PlaySounds(eBrokeSound);
}

void CNightVisionEffector::PlaySounds(EPlaySounds which)
{
    const IPlayer* const player = player_of(m_wearer.get());
    if (!player)
        return;

    const bool bPlaySoundFirstPerson = !!player->HUDview();
    switch (which)
    {
    case eStartSound: { m_sounds.PlaySound("NightVisionOnSnd", m_wearer->Position(), nullptr, bPlaySoundFirstPerson);
    }
    break;
    case eStopSound: { m_sounds.PlaySound("NightVisionOffSnd", m_wearer->Position(), nullptr, bPlaySoundFirstPerson);
    }
    break;
    case eIdleSound:
    {
        m_sounds.PlaySound("NightVisionIdleSnd", m_wearer->Position(), nullptr, bPlaySoundFirstPerson, true);
    }
    break;
    case eBrokeSound: { m_sounds.PlaySound("NightVisionBrokenSnd", m_wearer->Position(), nullptr, bPlaySoundFirstPerson);
    }
    break;
    default: NODEFAULT;
    }
}
