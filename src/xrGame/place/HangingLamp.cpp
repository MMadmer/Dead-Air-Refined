#include "pch_script.h"

#include "place/HangingLamp.h"
#include "place/extra_light.h"
#include "object/carried_sounds.h"
#include "object/things_air.h"
#include "xrCore/Tuning.h"
#include "xrEngine/LightAnimLibrary.h"
#include "xrEngine/xr_collide_form.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrPhysics/MathUtils.h"
#include "alife/xrServer_Objects_ALife.h"
#include "Include/xrRender/Kinematics.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "xrEngine/game_object_space.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "object/script_game_object.h"
#include "base/Hit.h"
#include "alife/xrServer_Object_Base.h"

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

namespace
{
// configs\engine\level_lamps.ltx
struct HangingLamp
{
    float blow;
    shared_str motion;
    float beam_quality, beam_intensity, beam_length;
    float own_light, own_cone;

    void Read(const Tuning::Section& in)
    {
        in(blow, "blow");
        in(motion, "motion");
        in(beam_quality, "beam_quality");
        in(beam_intensity, "beam_intensity");
        in(beam_length, "beam_length");
        in(own_light, "own_light", EPS);
        in(own_cone, "own_cone");
    }
};
const Tuning::Table<HangingLamp> g_hanging_lamp{"engine_hanging_lamp"};
} // namespace

CHangingLamp::CHangingLamp() : m_bState(true), fHealth(1.f) {}
CHangingLamp::~CHangingLamp()
{
    m_idle_sound.destroy();
    m_break_sound.destroy();
}
void CHangingLamp::RespawnInit()
{
    m_light.destroy();
    m_bState = true;
    fHealth = 1.f;
    if (Visual())
    {
        IKinematics* K = smart_cast<IKinematics*>(Visual());
        if (!K) // a non-skeletal visual from mod data
            return;
        K->LL_SetBonesVisible(BoneSet::all());
        K->CalculateBones_Invalidate();
        K->CalculateBones(TRUE);
    }
}

void CHangingLamp::Center(Fvector& C) const
{
    if (renderable.visual)
    {
        renderable.xform.transform_tiny(C, renderable.visual->getVisData().sphere.P);
    }
    else
    {
        C.set(XFORM().c);
    }
}

float CHangingLamp::Radius() const { return (renderable.visual) ? renderable.visual->getVisData().sphere.R : EPS; }
void CHangingLamp::Load(LPCSTR section)
{
    inherited::Load(section);
    m_useExtraLight = pSettings->read_if_exists<bool>(section, "use_extra_light", false);
    m_extraLightShadow = pSettings->read_if_exists<bool>(section, "use_extra_shadow", false);
    m_configVolumetricEnabled = pSettings->read_if_exists<bool>(section, "volumetric_enable", false);
    m_configVolumetricQuality =
        pSettings->read_if_exists<float>(section, "volumetric_quality", g_hanging_lamp->beam_quality);
    m_configVolumetricIntensity =
        pSettings->read_if_exists<float>(section, "volumetric_intensity", g_hanging_lamp->beam_intensity);
}
void CHangingLamp::net_Destroy()
{
    m_idle_sound.destroy();
    RespawnInit();
    if (Visual())
        CPHSkeleton::RespawnInit();
    inherited::net_Destroy();
}

bool CHangingLamp::net_Spawn(CSE_Abstract* DC)
{
    CSE_Abstract* e = (CSE_Abstract*)(DC);
    CSE_ALifeObjectHangingLamp* lamp = smart_cast<CSE_ALifeObjectHangingLamp*>(e);
    R_ASSERT(lamp);
    inherited::net_Spawn(DC);

    xr_delete(CForm);

    IRender_Light& light = m_light.create(
        lamp->flags.is(CSE_ALifeObjectHangingLamp::flTypeSpot) ? IRender_Light::SPOT : IRender_Light::POINT);
    m_light.set_bulb();
    m_light.follow(*this,
        lamp->flags.is(CSE_ALifeObjectHangingLamp::flPhysic) || !!smart_cast<IKinematicsAnimated*>(Visual()));
    if (Visual())
    {
        IKinematics* K = smart_cast<IKinematics*>(Visual());
        R_ASSERT(Visual() && smart_cast<IKinematics*>(Visual()));
        m_light.main.bone = K->LL_BoneID(lamp->light_main_bone.c_str());
        VERIFY(m_light.main.bone != BI_NONE);
        m_light.ambient.bone = K->LL_BoneID(lamp->light_ambient_bone.c_str());
        VERIFY(m_light.ambient.bone != BI_NONE);
        CForm = xr_new<CCF_Skeleton>(this);

        CInifile* user_data = K->LL_UserData();
        if (user_data && user_data->section_exist("sound"))
        {
            if (user_data->line_exist("sound", "idle_sound"))
                m_idle_sound.create(user_data->r_string("sound", "idle_sound"), st_Effect, sg_SourceType);
            if (user_data->line_exist("sound", "break_sound"))
                m_break_sound.create(user_data->r_string("sound", "break_sound"), st_Effect, sg_SourceType);
        }
    }
    light.set_shadow(!!lamp->flags.is(CSE_ALifeObjectHangingLamp::flCastShadow));
    m_light.set_range(lamp->range);
    light.set_virtual_size(lamp->m_virtual_size);
    light.set_cone(lamp->spot_cone_angle);
    light.set_texture(lamp->light_texture.c_str());

    const bool serverVolumetric = lamp->flags.is(CSE_ALifeObjectHangingLamp::flVolumetric);
    m_light.set_volumetric(serverVolumetric || m_configVolumetricEnabled);
    light.set_volumetric_quality(serverVolumetric ? lamp->m_volumetric_quality : m_configVolumetricQuality);
    light.set_volumetric_intensity(serverVolumetric ? lamp->m_volumetric_intensity : m_configVolumetricIntensity);
    const float configVolumetricDistance = _min(lamp->range, g_hanging_lamp->beam_length) / _max(lamp->range, EPS);
    light.set_volumetric_distance(serverVolumetric ? lamp->m_volumetric_distance : configVolumetricDistance);

    const CLAItem* track = LALib.FindItem(lamp->color_animator.c_str());
    float brightness = lamp->brightness;
    if (lamp->flags.is(CSE_ALifeObjectHangingLamp::flPointAmbient))
    {
        IRender_Light& ambient = m_light.create_ambient(lamp->m_ambient_power);
        ambient.set_shadow(false);
        m_light.set_ambient_range(lamp->m_ambient_radius);
        ambient.set_texture(lamp->m_ambient_texture.c_str());
    }
    else if (m_useExtraLight)
    {
        // The beam of a lamp of one colour is a part of it, whether the light round it burns or not; one with a colour
        // track shines with all of it. (MODDING.md, use_extra_light)
        const float beam = track ? 1.f : g_hanging_lamp->own_light;
        brightness *= beam;
        IRender_Light& bounce = m_light.create_ambient(g_extra_light->strength / beam, g_extra_light->reach);
        bounce.set_shadow(m_extraLightShadow);
        bounce.set_texture(lamp->light_texture.c_str());
        light.set_cone(lamp->spot_cone_angle * g_hanging_lamp->own_cone);
        m_light.set_bounce(1.f);
    }

    if (track)
        m_light.set_color(track, brightness);
    else
    {
        Fcolor color(lamp->color);
        color.a = 1.f;
        m_light.set_color(color.mul_rgb(brightness));
    }

    fHealth = lamp->m_health;

    CPHSkeleton::Spawn(e);
    if (smart_cast<IKinematicsAnimated*>(Visual()))
        smart_cast<IKinematicsAnimated*>(Visual())->PlayCycle(g_hanging_lamp->motion.c_str());
    if (smart_cast<IKinematics*>(Visual()))
    {
        smart_cast<IKinematics*>(Visual())->CalculateBones_Invalidate();
        smart_cast<IKinematics*>(Visual())->CalculateBones(TRUE);
        //.intepolate_pos
    }
    if (lamp->flags.is(CSE_ALifeObjectHangingLamp::flPhysic) && !Visual())
        Msg("! WARNING: lamp, obj name [%s],flag physics set, but has no visual", cName().c_str());
    Switch(Alive() && m_bState);

    setVisible((BOOL) !!Visual());
    setEnabled((BOOL) !!CForm);

    return (TRUE);
}

void CHangingLamp::SpawnInitPhysics(CSE_Abstract* D)
{
    CSE_ALifeObjectHangingLamp* lamp = smart_cast<CSE_ALifeObjectHangingLamp*>(D);
    if (lamp->flags.is(CSE_ALifeObjectHangingLamp::flPhysic))
        CreateBody(lamp);
    if (smart_cast<IKinematics*>(Visual()))
    {
        smart_cast<IKinematics*>(Visual())->CalculateBones_Invalidate();
        smart_cast<IKinematics*>(Visual())->CalculateBones(TRUE);
        //.intepolate_pos
    }
}

void CHangingLamp::CopySpawnInit()
{
    CPHSkeleton::CopySpawnInit();
    IKinematics* K = smart_cast<IKinematics*>(Visual());
    if (!K->LL_GetBoneVisible(m_light.main.bone))
        TurnOff();
}
void CHangingLamp::net_Save(NET_Packet& P)
{
    inherited::net_Save(P);
    CPHSkeleton::SaveNetState(P);
}

bool CHangingLamp::net_SaveRelevant() { return (TRUE); }
void CHangingLamp::save(NET_Packet& output_packet)
{
    inherited::save(output_packet);
    output_packet.w_u8((u8)m_bState);
}
void CHangingLamp::load(IReader& input_packet)
{
    inherited::load(input_packet);
    m_bState = (u8)input_packet.r_u8();
}
void CHangingLamp::shedule_Update(u32 dt)
{
    CPHSkeleton::Update(dt);

    inherited::shedule_Update(dt);
}

void CHangingLamp::UpdateCL()
{
    inherited::UpdateCL();

    if (m_pPhysicsShell)
        m_pPhysicsShell->InterpolateGlobalTransform(&XFORM());
}

void CHangingLamp::TurnOn()
{
    if (Alive())
        Switch(true);
}

void CHangingLamp::TurnOff() { Switch(false); }

void CHangingLamp::Switch(bool on)
{
    m_bState = on;
    m_light.set(on);
    if (!on)
        m_idle_sound.stop();
    else if (!m_idle_sound._feedback())
    {
        m_idle_sound.play_at_pos(nullptr, Position(), sm_Looped);
        carry_sound(m_idle_sound, *this);
    }
}

void CHangingLamp::Hit(SHit* pHDS)
{
    SHit HDS = *pHDS;
    if (const auto& listener = callback(GameObject::eHit))
        listener(lua_game_object(), HDS.power, HDS.dir, CGameObject::lua_game_object(HDS.who), HDS.bone());
    BOOL bWasAlive = Alive();

    if (m_pPhysicsShell)
        m_pPhysicsShell->applyHit(pHDS->p_in_bone_space, pHDS->dir, pHDS->impulse, pHDS->boneID, pHDS->hit_type);

    if (pHDS->boneID == m_light.main.bone)
        fHealth = 0.f;
    else
        fHealth -= pHDS->damage() * g_hanging_lamp->blow;

    if (bWasAlive && !Alive())
    {
        m_break_sound.play_at_pos(nullptr, Position());
        TurnOff();
    }
}

static BONE_P_MAP bone_map = BONE_P_MAP();
void CHangingLamp::CreateBody(CSE_ALifeObjectHangingLamp* lamp)
{
    if (!Visual())
        return;
    if (m_pPhysicsShell)
        return;

    IKinematics* pKinematics = smart_cast<IKinematics*>(Visual());

    m_pPhysicsShell = P_create_Shell();

    bone_map.clear();
    LPCSTR fixed_bones = lamp->fixed_bones.c_str();
    if (fixed_bones)
    {
        int count = _GetItemCount(fixed_bones);
        for (int i = 0; i < count; ++i)
        {
            string64 fixed_bone;
            _GetItem(fixed_bones, i, fixed_bone);
            u16 fixed_bone_id = pKinematics->LL_BoneID(fixed_bone);
            R_ASSERT2(BI_NONE != fixed_bone_id, "wrong fixed bone");
            bone_map.insert(std::make_pair(fixed_bone_id, physicsBone()));
        }
    }
    else
    {
        bone_map.insert(std::make_pair(pKinematics->LL_GetBoneRoot(), physicsBone()));
    }

    phys_shell_verify_object_model(*this);

    m_pPhysicsShell->build_FromKinematics(pKinematics, &bone_map);
    m_pPhysicsShell->set_PhysicsRefObject(this);
    m_pPhysicsShell->mXFORM.set(XFORM());
    m_pPhysicsShell->Activate(true); //,
    m_pPhysicsShell->SetAirResistance(); // 0.0014f,1.5f

    /////////////////////////////////////////////////////////////////////////////
    auto i = bone_map.begin(), e = bone_map.end();
    for (; i != e; ++i)
    {
        CPhysicsElement* fixed_element = i->second.element;
        /// R_ASSERT2(fixed_element,"fixed bone has no physics");
        if (fixed_element)
            fixed_element->Fix();
    }

    m_pPhysicsShell->mXFORM.set(XFORM());
    m_pPhysicsShell->SetAirResistance(g_things_air->air.x, g_things_air->air.y);
    SAllDDOParams disable_params;
    disable_params.Load(smart_cast<IKinematics*>(Visual())->LL_UserData());
    m_pPhysicsShell->set_DisableParams(disable_params);
    ApplySpawnIniToPhysicShell(&lamp->spawn_ini(), m_pPhysicsShell, fixed_bones[0] != '\0');
}

void CHangingLamp::net_Export(NET_Packet& P) { VERIFY(true); }
bool CHangingLamp::UsedAI_Locations() { return (FALSE); }

void CHangingLamp::script_register(lua_State* luaState)
{
    luabind::module(luaState)
    [
        luabind::class_<CHangingLamp, CGameObject>("hanging_lamp")
            .def(luabind::constructor<>())
            .def("turn_on", &CHangingLamp::TurnOn)
            .def("turn_off", &CHangingLamp::TurnOff)
            .def("is_on", &CHangingLamp::IsOn)
    ];
}
