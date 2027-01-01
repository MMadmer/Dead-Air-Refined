#include "StdAfx.h"
#include "creature/ai/phantom/phantom.h"
#include "object/Level.h"
#include "alife/xrServer_Objects_ALife_Monsters.h"
#include "xrCore/Animation/Motion.hpp"
#include "Include/xrRender/RenderVisual.h"
#include "Include/xrRender/KinematicsAnimated.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "base/Hit.h"
#include "object/ParticlesObject.h"
#include "object/PhysicsShellHolder.h"
#include "object/ShootingObject.h"
#include "xrEngine/IGame_Level.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects_Abstract.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\phantom_body.ltx
struct PhantomBodyData
{
    float health;
    shared_str birth, flight, contact, shot;
    float bursts_by, bursts_by_impulse;

    void Read(const Tuning::Section& in)
    {
        in(health, "health");
        in(birth, "birth");
        in(flight, "flight");
        in(contact, "contact");
        in(shot, "shot");
        in(bursts_by, "bursts_by");
        in(bursts_by_impulse, "bursts_by_impulse");
    }
};
const Tuning::Table<PhantomBodyData> g_phantom{"engine_phantom_body"};
} // namespace

CPhantom::CPhantom() : m_fly_particles(nullptr)
{
    fSpeed = fASpeed = 0.f;
    vHP.set(0, 0);
    fContactHit = 0.f;
    m_CurState = stInvalid;
    m_TgtState = stInvalid;
}

CPhantom::~CPhantom() {}
//---------------------------------------------------------------------
void CPhantom::Load(LPCSTR section)
{
    inherited::Load(section);
    //////////////////////////////////////////////////////////////////////////
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
    {
        self->GetSpatialData().type &= ~STYPE_VISIBLEFORAI;
        self->GetSpatialData().type &= ~STYPE_REACTTOSOUND;
    }
    //////////////////////////////////////////////////////////////////////////
    fSpeed = pSettings->r_float(section, "speed");
    fASpeed = pSettings->r_float(section, "angular_speed");
    fContactHit = pSettings->r_float(section, "contact_hit");

    LPCSTR snd_name = nullptr;
    m_state_data[stBirth].particles = pSettings->r_string(section, "particles_birth");
    snd_name = pSettings->r_string(section, "sound_birth");
    if (snd_name && snd_name[0])
        m_state_data[stBirth].sound.create(snd_name, st_Effect, sg_SourceType);

    m_state_data[stFly].particles = pSettings->r_string(section, "particles_fly");
    snd_name = pSettings->r_string(section, "sound_fly");
    if (snd_name && snd_name[0])
        m_state_data[stFly].sound.create(snd_name, st_Effect, sg_SourceType);

    m_state_data[stContact].particles = pSettings->r_string(section, "particles_contact");
    snd_name = pSettings->r_string(section, "sound_contact");
    if (snd_name && snd_name[0])
        m_state_data[stContact].sound.create(snd_name, st_Effect, sg_SourceType);

    m_state_data[stShoot].particles = pSettings->r_string(section, "particles_shoot");
    snd_name = pSettings->r_string(section, "sound_shoot");
    if (snd_name && snd_name[0])
        m_state_data[stShoot].sound.create(snd_name, st_Effect, sg_SourceType);
}
bool CPhantom::net_Spawn(CSE_Abstract* DC)
{
    CSE_ALifeCreaturePhantom* OBJ = smart_cast<CSE_ALifeCreaturePhantom*>(DC);
    VERIFY(OBJ);

    // select visual at first
    LPCSTR vis_name = OBJ->get_visual();
    if (!(vis_name && vis_name[0]))
    {
        LPCSTR visuals = pSettings->r_string(cNameSect(), "visuals");
        u32 cnt = _GetItemCount(visuals);
        string256 tmp;
        OBJ->set_visual(_GetItem(visuals, Random.randI(cnt), tmp));
    }

    SwitchToState(stBirth); // initial state (changed on load method in inherited::)

    OBJ->set_killer_id(u16(-1)); // Alundaio: Hack to prevent strange crash with dynamic phantoms

    // inherited
    if (!inherited::net_Spawn(DC))
        return FALSE;

    m_enemy = Level().CurrentEntity();
    VERIFY(m_enemy);

    // default init
    m_fly_particles = nullptr;
    SetfHealth(g_phantom->health);

    // orientate to enemy
    XFORM().k.sub(m_enemy->Position(), Position()).normalize();
    XFORM().j.set(0, 1, 0);
    XFORM().i.crossproduct(XFORM().j, XFORM().k);
    XFORM().k.getHP(vHP.x, vHP.y);

    // set animation
    IKinematicsAnimated* K = smart_cast<IKinematicsAnimated*>(Visual());
    m_state_data[stBirth].motion = K->ID_Cycle(g_phantom->birth);
    m_state_data[stFly].motion = K->ID_Cycle(g_phantom->flight);
    m_state_data[stContact].motion = K->ID_Cycle(g_phantom->contact);
    m_state_data[stShoot].motion = K->ID_Cycle(g_phantom->shot);

    VERIFY(K->LL_GetMotionDef(m_state_data[stBirth].motion)->flags & esmStopAtEnd);
    VERIFY(K->LL_GetMotionDef(m_state_data[stContact].motion)->flags & esmStopAtEnd);
    VERIFY(K->LL_GetMotionDef(m_state_data[stShoot].motion)->flags & esmStopAtEnd);

    // set state
    SwitchToState_internal(m_TgtState);

    setVisible(m_CurState > stIdle ? TRUE : FALSE);
    setEnabled(TRUE);

    return TRUE;
}
void CPhantom::net_Destroy()
{
    inherited::net_Destroy();

    // stop looped
    SStateData& sdata = m_state_data[stFly];
    sdata.sound.stop();
    CParticlesObject::Destroy(m_fly_particles);
}

//---------------------------------------------------------------------
// Animation Callbacks
void CPhantom::animation_end_callback(CBlend* B)
{
    CPhantom* phantom = (CPhantom*)B->CallbackParam;
    switch (phantom->m_CurState)
    {
    case stBirth: phantom->SwitchToState(stFly); break;
    case stContact: phantom->SwitchToState(stIdle); break;
    case stShoot: phantom->SwitchToState(stIdle); break;
    default: break;
    }
}
//---------------------------------------------------------------------
void CPhantom::SwitchToState_internal(EState new_state)
{
    if (!m_enemy)
        m_enemy = Level().CurrentEntity();

    if (new_state != m_CurState)
    {
        IKinematicsAnimated* K = smart_cast<IKinematicsAnimated*>(Visual());
        Fmatrix xform = XFORM_center();
        UpdateEvent = nullptr;
        // after event
        switch (m_CurState)
        {
        case stBirth: break;
        case stFly: break;
        case stContact:
        {
            SStateData& sdata = m_state_data[m_CurState];
            PlayParticles(sdata.particles.c_str(), FALSE, xform);
            if (m_enemy)
            {
                Fvector vE, vP;
                m_enemy->Center(vE);
                Center(vP);
                if (vP.distance_to_sqr(vE) < _sqr(Radius()))
                    PsyHit(m_enemy, fContactHit);
            }
            break;
        }
        case stShoot:
        {
            SStateData& sdata = m_state_data[m_CurState];
            PlayParticles(sdata.particles.c_str(), FALSE, xform);
            break;
        }
        case stIdle: break;
        default: break;
        }

        // before event
        switch (new_state)
        {
        case stBirth:
        {
            SStateData& sdata = m_state_data[new_state];
            PlayParticles(sdata.particles.c_str(), TRUE, xform);
            sdata.sound.play_at_pos(nullptr, xform.c);
            K->PlayCycle(sdata.motion, TRUE, animation_end_callback, this);
            break;
        }
        case stFly:
        {
            UpdateEvent = MakeDelegate<&CPhantom::OnFlyState>(this);
            SStateData& sdata = m_state_data[new_state];
            m_fly_particles = PlayParticles(sdata.particles.c_str(), FALSE, xform);
            sdata.sound.play_at_pos(nullptr, xform.c, sm_Looped);
            K->PlayCycle(sdata.motion);
            break;
        }
        case stContact:
        {
            UpdateEvent = MakeDelegate<&CPhantom::OnDeadState>(this);
            SStateData& sdata = m_state_data[new_state];
            sdata.sound.play_at_pos(nullptr, xform.c);
            K->PlayCycle(sdata.motion, TRUE, animation_end_callback, this);
            break;
        }
        case stShoot:
        {
            UpdateEvent = MakeDelegate<&CPhantom::OnDeadState>(this);
            SStateData& sdata = m_state_data[new_state];
            PlayParticles(sdata.particles.c_str(), TRUE, xform);
            sdata.sound.play_at_pos(nullptr, xform.c);
            K->PlayCycle(sdata.motion, TRUE, animation_end_callback, this);
        break;
        }
        case stIdle:
        {
            UpdateEvent = MakeDelegate<&CPhantom::OnIdleState>(this);
            SStateData& sdata = m_state_data[m_CurState];
            sdata.sound.stop();
            CParticlesObject::Destroy(m_fly_particles);
            break;
        }
        default: break;
        }
        m_CurState = new_state;
    }
}

void CPhantom::OnIdleState() { DestroyObject(); }
void CPhantom::OnFlyState()
{
    UpdateFlyMedia();
    if (g_Alive() && m_enemy)
    {
        Fvector vE, vP;
        m_enemy->Center(vE);
        Center(vP);
        if (vP.distance_to_sqr(vE) < _sqr(Radius() + m_enemy->Radius()))
        {
            SwitchToState(stContact);
            SHit HDS(g_phantom->bursts_by, Fvector().set(0, 0, 1), this, BI_NONE, Fvector().set(0, 0, 0),
                g_phantom->bursts_by_impulse,
                ALife::eHitTypeFireWound, 0.0f, false);
            Hit(&HDS);
        }
    }
}
void CPhantom::OnDeadState() { UpdateFlyMedia(); }
void CPhantom::UpdateFlyMedia()
{
    if (!m_enemy)
        m_enemy = Level().CurrentEntity();
    if (!m_enemy)
        return;

    UpdatePosition(m_enemy->Position());
    Fmatrix xform = XFORM_center();
    // update particles
    if (m_fly_particles)
    {
        Fvector vel;
        vel.sub(m_enemy->Position(), Position()).normalize_safe().mul(fSpeed);
        m_fly_particles->UpdateParent(xform, vel);
    }
    // update sound
    if (m_state_data[stFly].sound._feedback())
        m_state_data[stFly].sound.set_position(xform.c);
}
//---------------------------------------------------------------------

void CPhantom::shedule_Update(u32 DT)
{
    spatial.type &= ~STYPE_VISIBLEFORAI;

    inherited::shedule_Update(DT);

    IKinematicsAnimated* K = smart_cast<IKinematicsAnimated*>(Visual());
    K->UpdateTracks();
}

void CPhantom::UpdateCL()
{
    inherited::UpdateCL();

    if (!UpdateEvent.empty())
        UpdateEvent();
    if (m_TgtState != m_CurState)
        SwitchToState_internal(m_TgtState);
}
//---------------------------------------------------------------------
// void CPhantom::Hit	(float P, Fvector &dir, IGameObject* who, s16 element,Fvector p_in_object_space, float impulse,
// ALife::EHitType hit_type)
void CPhantom::Hit(SHit* pHDS)
{
    if (m_TgtState == stFly)
        SwitchToState(stShoot);
    if (g_Alive())
    {
        inherited::Hit(pHDS);
    }
}
//---------------------------------------------------------------------
Fmatrix CPhantom::XFORM_center()
{
    Fvector center;
    Center(center);
    Fmatrix xform = XFORM();
    return xform.translate_over(center);
}

CParticlesObject* CPhantom::PlayParticles(const shared_str& name, BOOL bAutoRemove, const Fmatrix& xform)
{
    CParticlesObject* ps = CParticlesObject::Create(name.c_str(), bAutoRemove);
    ps->UpdateParent(xform, zero_vel);
    ps->Play(false);
    return bAutoRemove ? nullptr : ps;
}

//---------------------------------------------------------------------
void CPhantom::UpdatePosition(const Fvector& tgt_pos)
{
    float tgt_h, tgt_p;
    Fvector tgt_dir, cur_dir;
    tgt_dir.sub(tgt_pos, Position());
    tgt_dir.getHP(tgt_h, tgt_p);

    angle_lerp(vHP.x, tgt_h, fASpeed, Device.fTimeDelta);
    angle_lerp(vHP.y, tgt_p, fASpeed, Device.fTimeDelta);

    cur_dir.setHP(vHP.x, vHP.y);

    Fvector prev_pos = Position();
    XFORM().rotateY(-vHP.x);
    Position().mad(prev_pos, cur_dir, fSpeed * Device.fTimeDelta);
}

void CPhantom::PsyHit(const IGameObject* object, float value)
{
    SHit HS;
    HS.whoID = ID();
    HS.weaponID = ID();
    HS.dir = Fvector().set(0.f, 1.f, 0.f);
    HS.power = value;
    HS.boneID = BI_NONE;
    HS.p_in_bone_space = Fvector().set(0.f, 0.f, 0.f);
    HS.impulse = 0.f;
    HS.hit_type = ALife::eHitTypeTelepatic;
    Level().Post(GameEvent::Hit(object->ID(), HS));
}

//---------------------------------------------------------------------
// Core events
void CPhantom::save(NET_Packet& output_packet)
{
}
void CPhantom::load(IReader& input_packet)
{
}
void CPhantom::net_Export(NET_Packet& P) // export to server
{
    // export

    u8 flags = 0;
    P.w_float(GetfHealth());

    P.w_float(0);
    P.w_u32(0);
    P.w_u32(0);

    P.w_u32(Device.dwTimeGlobal);
    P.w_u8(flags);

    float yaw, pitch, bank;
    XFORM().getHPB(yaw, pitch, bank);
    P.w_float /*w_angle8*/ (yaw);
    P.w_float /*w_angle8*/ (yaw);
    P.w_float /*w_angle8*/ (pitch);
    P.w_float /*w_angle8*/ (0);
    P.w_u8(u8(g_Team()));
    P.w_u8(u8(g_Squad()));
    P.w_u8(u8(g_Group()));
}
