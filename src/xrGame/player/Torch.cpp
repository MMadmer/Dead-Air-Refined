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

constexpr pcstr TORCH_DEFINITION = "torch_definition";
static const float TORCH_INERTION_SPEED_MIN = 0.5f;
static const Fvector TORCH_OFFSET = {-0.2f, +0.1f, -0.3f};
static const Fvector TORCH_OFFSET2 = {-0.2f, +0.1f, -0.3f};
static const Fvector OMNI_OFFSET = {-0.2f, +0.1f, -0.1f};
static const float OPTIMIZATION_DISTANCE = 100.f;

namespace
{
struct TorchExtendedConfig
{
    Fvector omniOffset{OMNI_OFFSET};
    Fvector torch2Offset{TORCH_OFFSET2};
    float inertionSpeedMin{TORCH_INERTION_SPEED_MIN};
    float inertionSpeedMax{};
    bool hasInertionSpeedMax{};
};

// Keep opt-in 1.0 tuning out of CTorch's native layout.
xr_flat_hash_map<const CTorch*, TorchExtendedConfig> torchExtendedConfigs;

TorchExtendedConfig& torch_extended_config(const CTorch* torch)
{
    return torchExtendedConfigs.try_emplace(torch).first->second;
}

// How the actor's beam moves against his look (CTorch::UpdateBeam), in radians.
namespace beam_motion
{
constexpr float LAG_LIMIT = deg2rad(5.f);    // the widest lag behind a turn
constexpr float LAG_FULL_SPEED = PI_DIV_6;   // the angle behind the look torch_inertion_speed_max is given for
constexpr float LAG_RATE_MIN = 4.f;          // how fast the beam catches up for any keys, 1/s
constexpr float SPRING = 16.f;               // the spring's own rate, 1/s: at rest a third of a second after a turn
constexpr float DAMPING = 0.6f;              // under a tenth of the lag swings past the look
constexpr float SWAY_WALK = 1.2f;            // sideways, of the camera bobbing's amplitude: 0.4 degrees at a walk
constexpr float SWAY_RUN = 2.4f;             // 0.9 degrees at a run
constexpr float SWAY_UP = 0.6f;              // up and down, of the sideways sway
constexpr float SWAY_BLEND_TIME = 0.2f;      // between a walk and a run, s
constexpr float BREATH_SPEED = 1.5f;         // a breath in 4 s
constexpr float BREATH_PITCH = deg2rad(0.14f);
constexpr float BREATH_HEADING = deg2rad(0.1f);
constexpr float LANDING_DIP = deg2rad(1.2f); // the depth of the dip of a landing
constexpr float LANDING_DIP_HARD = deg2rad(2.5f);
} // namespace beam_motion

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
      m_delta_h(0), m_switched_on(false),
      m_torch_inertion(5.f),
      m_bNightVisionEnabled(false), m_bNightVisionOn(false), m_night_vision(nullptr)
{
    m_torch_offset = TORCH_OFFSET;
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
    m_torch_offset = READ_IF_EXISTS(pSettings, r_fvector3, section, "torch_offset", TORCH_OFFSET);

    TorchExtendedConfig& config = torch_extended_config(this);
    config.omniOffset = READ_IF_EXISTS(pSettings, r_fvector3, section, "omni_offset", OMNI_OFFSET);
    config.inertionSpeedMin = _max(
        0.f, READ_IF_EXISTS(pSettings, r_float, section, "torch_inertion_speed_min", TORCH_INERTION_SPEED_MIN));
    config.hasInertionSpeedMax = pSettings->line_exist(section, "torch_inertion_speed_max");
    if (config.hasInertionSpeedMax)
    {
        config.inertionSpeedMax = _max(
            config.inertionSpeedMin, pSettings->r_float(section, "torch_inertion_speed_max"));
    }

    m_NightVisionSect = pSettings->read_if_exists<pcstr>(section, "nightvision_sect", "");
    m_bNightVisionEnabled = m_NightVisionSect.size() || pSettings->r_bool(section, "night_vision");

    if (pSettings->line_exist(section, "snd_turn_on"))
        m_sounds.LoadSound(section, "snd_turn_on", "sndTurnOn", false, SOUND_TYPE_ITEM_USING);
    if (pSettings->line_exist(section, "snd_turn_off"))
        m_sounds.LoadSound(section, "snd_turn_off", "sndTurnOff", false, SOUND_TYPE_ITEM_USING);
}

void CTorch::SwitchNightVision()
{
    SwitchNightVision(!m_bNightVisionOn);
}

void CTorch::SwitchNightVision(bool vision_on, bool use_sounds)
{
    if (!m_bNightVisionEnabled)
        return;

    m_bNightVisionOn = vision_on;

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

void CTorch::Switch()
{
    bool bActive = !m_switched_on;
    Switch(bActive);
}

void CTorch::SwitchLamp(bool light_on)
{
    m_switched_on = light_on;
    AimAnew();
    da_ai_sense_on_torch(*this, light_on);

    if (light_trace_bone.c_str())
    {
        IKinematics* visual = smart_cast<IKinematics*>(Visual());
        VERIFY(visual);
        visual->LL_SetBoneVisible(visual->LL_BoneID(light_trace_bone), light_on, TRUE);
        visual->CalculateBones(TRUE);
    }
}

void CTorch::Switch(bool light_on)
{
    SwitchLamp(light_on);
    const bool burns = light_on && can_use_dynamic_lights();
    m_light.set(burns);
    m_glow.set(burns && !smart_cast<CActor*>(H_Parent()));
}

// The torch leaves its owner or dies, and the second beam goes out with it. Not in Switch: scripts call that whenever the
// torch reads as off, which a flickering beam does every few frames, and the headlamp has to survive it.
void CTorch::TurnOff()
{
    Switch(false);
    m_second_light.set(false);
}

void CTorch::Switch2(bool light_on)
{
    SwitchLamp(light_on);
    const bool burns = light_on && can_use_dynamic_lights();
    // The torch of a stalker has no second beam.
    m_second_light.set(burns && (!H_Parent() || smart_cast<CActor*>(H_Parent())));
    m_glow.set(burns);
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

bool CTorch::torch_active() const { return (m_switched_on); }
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
    using namespace beam_motion;

    const Fvector2 turn = {
        angle_difference_signed(look.x, m_beam.look.x), angle_difference_signed(look.y, m_beam.look.y) };
    m_beam.look = look;
    // A switch may ask for the beam once more in a frame it has moved in.
    const float dt = std::exchange(m_beam.frame, Device.dwFrame) != Device.dwFrame ? Device.fTimeDelta : 0.f;
    if (dt > EPS_S)
    {
        // How fast the beam catches up, 1/s: what the speeds of the keys give at the widest lag.
        const TorchExtendedConfig& config = torch_extended_config(this);
        const float speedMax = config.hasInertionSpeedMax ?
            config.inertionSpeedMax : _max(config.inertionSpeedMin, m_torch_inertion + config.inertionSpeedMin);
        const float rate = _max(LAG_RATE_MIN,
            (speedMax - config.inertionSpeedMin) / LAG_FULL_SPEED + config.inertionSpeedMin / LAG_LIMIT);

        // A steady turn holds the beam behind the look by the turn's speed over the rate, up to the limit.
        const float speed = turn.magnitude() / dt;
        const float lag = speed > EPS_S ? LAG_LIMIT * std::tanh(speed / (rate * LAG_LIMIT)) / (speed * dt) : 0.f;

        const u32 state = actor.MovingState();
        const bool landing = state & (ACTOR_DEFS::mcLanding | ACTOR_DEFS::mcLanding2);
        if (landing && !m_beam.landing)
        {
            // A push takes a spring of this damping half of the push's speed over its rate away.
            const float dip = state & ACTOR_DEFS::mcLanding2 ? LANDING_DIP_HARD : LANDING_DIP;
            m_beam.velocity.y -= 2.f * SPRING * dip;
        }
        m_beam.landing = landing;

        // The spring's exact step: the same motion at any frame rate.
        const float swing = SPRING * std::sqrt(1.f - DAMPING * DAMPING);
        const float fade = std::exp(-DAMPING * SPRING * dt);
        const float c = _cos(swing * dt), s = _sin(swing * dt) / swing;
        const auto spring = [&](float& offset, float& velocity, float rest)
        {
            const float x = offset - rest, v = velocity;
            offset = rest + fade * (x * c + (v + DAMPING * SPRING * x) * s);
            velocity = fade * (v * c - (DAMPING * v + SPRING * x) * SPRING * s);
        };
        spring(m_beam.offset.x, m_beam.velocity.x, -turn.x * lag);
        spring(m_beam.offset.y, m_beam.velocity.y, -turn.y * lag);

        const float run = isActorAccelerated(state, actor.IsZoomAimingMode()) ? 1.f : 0.f;
        m_beam.run += (run - m_beam.run) * (1.f - std::exp(-dt / SWAY_BLEND_TIME));
        m_beam.breath = std::fmod(m_beam.breath + BREATH_SPEED * dt, PI_MUL_4);
    }

    Fvector2 beam = { look.x + m_beam.offset.x + BREATH_HEADING * _sin(m_beam.breath * 0.5f),
        look.y + m_beam.offset.y + BREATH_PITCH * _sin(m_beam.breath) };
    // Side to side once a stride, down with every foot. The actor has no bobbing in a vehicle.
    if (const auto* bobbing = static_cast<CEffectorBobbing*>(actor.Cameras().GetCamEffector(eCEBobbing)))
    {
        const float sway = bobbing->StepAmplitude() * (SWAY_WALK + (SWAY_RUN - SWAY_WALK) * m_beam.run);
        beam.x += sway * _sin(bobbing->StepPhase());
        beam.y -= sway * SWAY_UP * _cos(bobbing->StepPhase() * 2.f);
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

    if (!m_switched_on)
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
        m_switched_on = false;
        m_light.set(false);
        m_second_light.set(false);
        m_glow.set(false);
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
    if (!carrier || carrier->XFORM().c.distance_to_sqr(Device.vCameraPosition) < _sqr(OPTIMIZATION_DISTANCE))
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
    //	P.w_u8						(m_switched_on ? 1 : 0);

    u8 F = 0;
    F |= (m_switched_on ? eTorchActive : 0);
    F |= (m_bNightVisionOn ? eNightVisionActive : 0);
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

    if (!enabled() && m_switched_on)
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
