#include "StdAfx.h"
#include "object/PHDestroyable.h"
#include "object/PhysicsShellHolder.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Objects_ALife.h"
#include "object/Level.h"
#include "xrPhysics/PhysicsShell.h"
#include "object/debris.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/game_graph.h"

#include "xrPhysics/MathUtils.h"
#ifdef DEBUG
#include "xrPhysics/IPHWorld.h"
#endif

#include "Include/xrRender/Kinematics.h"
#include "object/debris_body.h"
#include "object/GameObject.h"
#include "object/IPlayer.h"
#include "object/PHDestroyableNotificate.h"
#include "object/PHSkeleton.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"
#include "alife/xrServer_Objects_Abstract.h"
#include "base/xrServer_Space.h"

/*
[impulse_transition_to_parts]
random_min              =1       ; х массу объекта = величина случайно направленного импульса
; с случайн				о выбранной точкой приложения в пределах нового обекта
random_hit_imp         =0.1     ; х величена хит - импульса =............

;ref_bone                       ; кость из по которой определяется скорость для частей у который связь не задана по
умолчанию рут
imp_transition_factor  =0.1     ; фактор с которым прикладывается хит по исходному объекту ко всем частям
lv_transition_factor   =1       ; коэффициент передачи линейной скорости
av_transition_factor   =1       ; коэффициент передачи угловой скорости

[impulse_transition_from_source_bone]
source_bone            =0       ; ref_bone
imp_transition_factor  =1       ; коэффициент передачи импульса
lv_transition_factor   =1       ; коэффициент передачи линейной скорости
av_transition_factor   =1       ; коэффициент передачи угловой скорости

*/
namespace
{
struct Transition
{
    float random_min{1.f};
    float random_hit{1.f};
    float impulse{1.f};
    float linear{1.f};
    float angular{1.f};
    u16 bone;

    Transition(IKinematics& own, const CInifile* part) : bone(own.LL_GetBoneRoot())
    {
        constexpr pcstr to_parts = "impulse_transition_to_parts";
        constexpr pcstr from_source = "impulse_transition_from_source_bone";
        const CInifile* whole = own.LL_UserData();
        if (whole && whole->section_exist(to_parts))
        {
            random_min = whole->r_float(to_parts, "random_min");
            random_hit = whole->r_float(to_parts, "random_hit_imp");
            Take(own, *whole, to_parts);
        }
        if (part && part->section_exist(from_source))
            Take(own, *part, from_source);
    }

private:
    void Take(IKinematics& own, const CInifile& ini, pcstr section)
    {
        if (ini.line_exist(section, "ref_bone"))
            bone = own.LL_BoneID(ini.r_string(section, "ref_bone"));
        impulse = ini.r_float(section, "imp_transition_factor");
        linear = ini.r_float(section, "lv_transition_factor");
        angular = ini.r_float(section, "av_transition_factor");
    }
};

struct PartMotion
{
    Fvector velocity;
    Fvector spin;
    Fvector struck{}; // where the hit was, with its share of the impulse
    Fvector hit{};
    Fvector random; // the impulse at the centre
};

PartMotion motion_of(CPhysicsShellHolder& owner, const SHit& hit, const Transition& transition, const Fvector& centre, float mass)
{
    PartMotion motion;
    const CPhysicsElement* element = owner.PPhysicsShell()->get_Element(transition.bone);
    element->GetPointVel(motion.velocity, centre);
    motion.velocity.mul(transition.linear);
    element->get_AngularVel(motion.spin);
    motion.spin.mul(transition.angular);

    float random = transition.random_min * mass;
    if (hit.is_valide() && hit.bone() != BI_NONE)
    {
        Fmatrix bone;
        bone.mul_43(owner.XFORM(), PKinematics(owner.Visual())->LL_GetTransform(hit.bone()));
        bone.transform_tiny(motion.struck, hit.bone_space_position());
        motion.hit.mul(hit.direction(), hit.phys_impulse() * transition.impulse);
        random += transition.random_hit * hit.phys_impulse();
    }
    motion.random.random_dir().mul(random);
    return motion;
}
} // namespace

CPHDestroyable::CPHDestroyable()
{
    m_flags.flags = 0;
    m_flags.set(fl_released, true);
    m_depended_objects = 0;
}
/////////spawn object representing destroyed
/// item//////////////////////////////////////////////////////////////////////////////////
void CPHDestroyable::GenSpawnReplace(u16 ref_id, LPCSTR section, shared_str visual_name)
{
    CSE_Abstract* D = F_entity_Create(section); //*cNameSect()
    VERIFY(D);
    CSE_Visual* V = smart_cast<CSE_Visual*>(D);
    V->set_visual(visual_name.c_str());
    CSE_PHSkeleton* l_tpPHSkeleton = smart_cast<CSE_PHSkeleton*>(D);
    VERIFY(l_tpPHSkeleton);
    l_tpPHSkeleton->source_id = ref_id;
    // init

    // Send
    D->s_name = section; //*cNameSect()
    D->ID_Parent = u16(-1);
    InitServerObject(D);
    NET_Packet P;
    D->Spawn_Write(P, TRUE);
    Level().Send(P);
    // Destroy
    F_entity_Destroy(D);
    m_depended_objects++;;
};

void CPHDestroyable::InitServerObject(CSE_Abstract* D)
{
    CPhysicsShellHolder* obj = PPhysicsShellHolder();
    CSE_ALifeDynamicObjectVisual* l_tpALifeDynamicObject = smart_cast<CSE_ALifeDynamicObjectVisual*>(D);
    VERIFY(l_tpALifeDynamicObject);

    l_tpALifeDynamicObject->m_tGraphID = obj->ai_location().game_vertex_id();
    l_tpALifeDynamicObject->m_tNodeID = obj->ai_location().level_vertex_id();

    D->set_name_replace("");
    D->s_RP = 0xff;
    D->ID = 0xffff;

    D->ID_Phantom = 0xffff;
    D->o_Position = obj->Position();
    if (ai().get_alife())
        l_tpALifeDynamicObject->m_tGraphID = ai().game_graph().current_level_vertex();
    else
        l_tpALifeDynamicObject->m_tGraphID = 0xffff;
    obj->XFORM().getXYZ(D->o_Angle);
    D->s_flags.assign(M_SPAWN_OBJECT_LOCAL);
    D->RespawnTime = 0;
}

void CPHDestroyable::PhysicallyRemoveSelf()
{
    CPhysicsShellHolder* obj = PPhysicsShellHolder();

    if (IPlayer* const player = player_of(obj))
    {
        player->DropShell();
    }
    else
    {
        obj->PPhysicsShell()->Disable();
        obj->PPhysicsShell()->DisableCollision();
    }

    obj->setVisible(FALSE);
    obj->setEnabled(FALSE);
}

void CPHDestroyable::PhysicallyRemovePart(CPHDestroyableNotificate* dn)
{
    CPhysicsShellHolder* sh = dn->PPhysicsShellHolder();
    CPhysicsShell* s = sh->PPhysicsShell();
    sh->setVisible(FALSE);
    sh->setEnabled(FALSE);
    s->Disable();
    s->DisableCollision();
}

void CPHDestroyable::Destroy(u16 source_id /*=u16(-1)*/, LPCSTR section /*="ph_skeleton_object"*/)
{
    if (!CanDestroy())
        return;
    m_notificate_objects.clear();
    CPhysicsShellHolder* obj = PPhysicsShellHolder();
    CPHSkeleton* phs = obj->PHSkeleton();
    if (phs)
        phs->SetNotNeedSave();
    if (obj->PPhysicsShell())
        obj->PPhysicsShell()->Enable();
    obj->processing_activate();
    // What a whirlwind has torn apart it keeps in the air, and a creature's remains are searched: they stay objects.
    const bool breaks_itself = source_id == obj->ID();
    if (breaks_itself)
        m_flags.set(fl_released, false);
    m_debris.clear();
    m_debris_time = READ_IF_EXISTS(pSettings, r_float, section, "remove_time", 0.f);
    for (const shared_str& model : m_destroyed_obj_visual_names)
    {
        if (breaks_itself && debris::takes_part(model))
            m_debris.push_back(model);
        else
            GenSpawnReplace(source_id, section, model);
    }
    m_flags.set(fl_destroyed, true);
    if (breaks_itself && !m_depended_objects)
        ReleaseParts();
}

void CPHDestroyable::Load(CInifile* ini, LPCSTR section)
{
    m_flags.set(fl_destroyable, false);
    if (ini->line_exist(section, "destroyed_vis_name"))
    {
        m_flags.set(fl_destroyable, true);
        m_destroyed_obj_visual_names.push_back(ini->r_string(section, "destroyed_vis_name"));
    }
    else
    {
        CInifile::Sect& data = ini->r_section(section);
        if (data.Data.size() > 0)
            m_flags.set(fl_destroyable, true);
        for (const auto& I : data.Data)
        {
            if (I.first.empty())
                continue;

            u32 count = 1;
            if (!I.second.empty())
                count = atoi(I.second.c_str());

            for (u32 i = 0; i < count; ++i)
                m_destroyed_obj_visual_names.push_back(I.first);
        }
    }
    for (const shared_str& model : m_destroyed_obj_visual_names)
        debris::announce_part(model);
}
void CPHDestroyable::Load(LPCSTR section)
{
    m_flags.set(fl_destroyable, false);

    if (pSettings->line_exist(section, "destroyed_vis_name"))
    {
        m_flags.set(fl_destroyable, true);
        m_destroyed_obj_visual_names.push_back(pSettings->r_string(section, "destroyed_vis_name"));
    }
}

void CPHDestroyable::Init() { m_depended_objects = 0; }
void CPHDestroyable::RespawnInit()
{
    m_flags.set(fl_destroyed, false);
    m_flags.set(fl_released, true);
    m_destroyed_obj_visual_names.clear();
    m_notificate_objects.clear();
    m_debris.clear();
    m_depended_objects = 0;
}
void CPHDestroyable::SheduleUpdate(u32 dt)
{
    if (!m_flags.test(fl_destroyed) || !m_flags.test(fl_released))
        return;
    CPhysicsShellHolder* obj = PPhysicsShellHolder();

    if (CanRemoveObject())
    {
        obj->DestroyObject();
    }
}

void CPHDestroyable::NotificatePart(CPHDestroyableNotificate* dn)
{
    CPhysicsShell* own_shell = PPhysicsShellHolder()->PPhysicsShell();
    CPhysicsShell* new_shell = dn->PPhysicsShellHolder()->PPhysicsShell();
    IKinematics* own_K = smart_cast<IKinematics*>(PPhysicsShellHolder()->Visual());
    IKinematics* new_K = smart_cast<IKinematics*>(dn->PPhysicsShellHolder()->Visual());
    VERIFY(own_K && new_K && own_shell && new_shell);
    CInifile* own_ini = own_K->LL_UserData();
    CInifile* new_ini = new_K->LL_UserData();

    Fmatrix own_transform;
    own_shell->GetGlobalTransformDynamic(&own_transform);
    new_shell->SetGlTransformDynamic(own_transform);

    if (own_ini && own_ini->section_exist("impulse_transition_to_parts") && own_ini->section_exist("collide_parts"))
    {
        if (own_ini->line_exist("collide_parts", "small_object"))
            new_shell->SetSmall();
        if (own_ini->line_exist("collide_parts", "ignore_small_objects"))
            new_shell->SetIgnoreSmall();
    }

    const Transition transition(*own_K, new_ini);
    for (u16 i = 0; i < new_shell->get_ElementsNumber(); ++i)
    {
        CPhysicsElement* e = new_shell->get_ElementByStoreOrder(i);
        const PartMotion motion =
            motion_of(*PPhysicsShellHolder(), m_fatal_hit, transition, e->mass_Center(), e->getMass());
        if (const float impulse = motion.hit.magnitude(); impulse > 0.f)
            e->applyImpulseVsGF(motion.struck, Fvector().div(motion.hit, impulse), impulse);
        e->applyImpulse(motion.random, 1.f);
        e->set_LinearVel(motion.velocity);
        e->set_AngularVel(motion.spin);
    }

    new_shell->Enable();
    new_shell->EnableCollision();
    dn->PPhysicsShellHolder()->setVisible(TRUE);
    dn->PPhysicsShellHolder()->setEnabled(TRUE);

    if (own_shell->IsGroupObject())
        new_shell->RegisterToCLGroup(own_shell->GetCLGroup()); // CollideBits
    CPHSkeleton* ps = dn->PPhysicsShellHolder()->PHSkeleton();
    if (ps)
    {
        if (own_ini && own_ini->section_exist("autoremove_parts"))
        {
            ps->SetAutoRemove(
                READ_IF_EXISTS(own_ini, r_u32, "autoremove_parts", "time", ps->DefaultExitenceTime() / 1000) * 1000);
        }

        if (new_ini && new_ini->section_exist("autoremove"))
        {
            ps->SetAutoRemove(
                READ_IF_EXISTS(new_ini, r_u32, "autoremove", "time", ps->DefaultExitenceTime() / 1000) * 1000);
        }
    }
}

void CPHDestroyable::NotificateDestroy(CPHDestroyableNotificate* dn)
{
    VERIFY(m_depended_objects);
    VERIFY(!physics_world()->Processing());
    m_depended_objects--;
    PhysicallyRemovePart(dn);
    m_notificate_objects.push_back(dn);
    if (!m_depended_objects)
    {
        for (CPHDestroyableNotificate* part : m_notificate_objects)
            NotificatePart(part);
        ReleaseParts();
    }
}

void CPHDestroyable::ThrowDebris()
{
    CPhysicsShellHolder& owner = *PPhysicsShellHolder();
    IKinematics& own = *PKinematics(owner.Visual());
    const Transition transition(own, nullptr);
    debris::Broken broken;
    owner.PPhysicsShell()->GetGlobalTransformDynamic(&broken.place);
    if (const CInifile* ini = own.LL_UserData(); ini && ini->section_exist("autoremove_parts"))
        broken.lifetime = READ_IF_EXISTS(ini, r_float, "autoremove_parts", "time", m_debris_time);
    for (const shared_str& model : m_debris)
    {
        broken.model = model;
        debris::fall_apart(broken, [&](debris::Body& body, u16, u32) {
            const PartMotion motion = motion_of(owner, m_fatal_hit, transition, body.place.c, body.mass());
            body.velocity = motion.velocity;
            body.spin = motion.spin;
            body.push(motion.struck, motion.hit);
            body.push(body.place.c, motion.random);
        });
    }
}

void CPHDestroyable::ReleaseParts()
{
    ThrowDebris();
    PhysicallyRemoveSelf();
    m_notificate_objects.clear();
    m_debris.clear();
    m_flags.set(fl_released, true);
}

// Where it struck and how hard is what the parts fly by; whoever struck may be gone before the parts are.
void CPHDestroyable::SetFatalHit(const SHit& hit)
{
    m_fatal_hit = hit;
    m_fatal_hit.who = nullptr;
}
