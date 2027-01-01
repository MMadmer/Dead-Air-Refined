#include "StdAfx.h"
#include "object/PHSkeleton.h"
#include "object/PhysicsShellHolder.h"
#include "alife/xrServer_Objects_ALife.h"
#include "object/CharacterPhysicsSupport.h"
#include "object/gore.h"
#include "object/Level.h"
#include "xrPhysics/PHDefs.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrPhysics/PHSynchronize.h"
#include "xrPhysics/MathUtils.h"
#include "Include/xrRender/Kinematics.h"

#include "xrAICore/Navigation/ai_object_location.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/game_graph.h"
#include "object/GameObject.h"
#include "object/parts/object_parts.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "xrPhysics/PHNetState.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"
#include "alife/xrServer_Objects_Abstract.h"
#include "base/xrServer_Space.h"

#define F_MAX 3.402823466e+38F

bool IC CheckObjectSize(IKinematics* K)
{
    u16 bcount = K->LL_BoneCount();
    for (u16 i = 0; i < bcount; ++i)
    {
        if (K->LL_GetBoneVisible(i))
        {
            Fobb obb = K->LL_GetBox(i);
            if (check_obb_sise(obb))
                return true;
        }
    }
    return false;
}

CPHSkeleton::CPHSkeleton() { Init(); }
CPHSkeleton::~CPHSkeleton() { ClearUnsplited(); }
void CPHSkeleton::RespawnInit()
{
    m_gore.reset();
    IKinematics* K = smart_cast<IKinematics*>(PPhysicsShellHolder()->Visual());
    if (K)
    {
        K->LL_SetBoneRoot(0);
        K->LL_SetBonesVisible(BoneSet::all());
        K->CalculateBones_Invalidate();
        K->CalculateBones(TRUE);
    }
    Init();
    ClearUnsplited();
}

void CPHSkeleton::Init()
{
    m_remove_time = u32(-1);
    b_removing = false;
    m_startup_anim = nullptr;
}

bool CPHSkeleton::Spawn(CSE_Abstract* D)
{
    CSE_PHSkeleton* po = smart_cast<CSE_PHSkeleton*>(D);
    VERIFY(po);

    m_flags = po->_flags;
    CSE_Visual* visual = smart_cast<CSE_Visual*>(D);
    VERIFY(visual);
    m_startup_anim = visual->startup_animation;
    CPHSkeleton* source = nullptr;
    if (po->_flags.test(CSE_PHSkeleton::flSpawnCopy))
    {
        IGameObject* const whole = Level().Objects.net_Find(po->source_id);
        source = smart_cast<CPHSkeleton*>(whole);
        // The skeleton of a creature is a part of its physics, not the creature itself.
        if (CPhysicsShellHolder* const creature = source ? nullptr : smart_cast<CPhysicsShellHolder*>(whole))
            source = creature->character_physics_support();
        VERIFY(source);
    }
    if (source)
    {
        R_ASSERT2(source, "no source");
        source->UnsplitSingle(this);
        m_flags.set(CSE_PHSkeleton::flSpawnCopy, FALSE);
        po->_flags.set(CSE_PHSkeleton::flSpawnCopy, FALSE);
        po->source_id = BI_NONE;
        return true;
    }
    else
    {
        CPhysicsShellHolder* obj = PPhysicsShellHolder();
        IKinematics* K = nullptr;
        if (obj->Visual())
        {
            K = smart_cast<IKinematics*>(obj->Visual());
            if (K)
            {
                K->LL_SetBoneRoot(po->saved_bones.root_bone);
                obj->LoadBonesVisible(*K, po->saved_bones.bones_mask);
                if (m_gore)
                    m_gore->show();
            }
        }
        SpawnInitPhysics(D);
        if (ObjectParts* const parts = obj->parts(); parts && obj->PPhysicsShell())
            parts->body_made(*obj->PPhysicsShell());
        RestoreNetState(po);
        if (obj->PPhysicsShell() && obj->PPhysicsShell()->isFullActive())
            obj->PPhysicsShell()->GetGlobalTransformDynamic(&obj->XFORM());

        CPHDestroyableNotificate::spawn_notificate(D);

        if (K)
        {
            CInifile* ini = K->LL_UserData();
            if (ini && ini->section_exist("collide"))
            {
                if (ini->line_exist("collide", "not_collide_parts"))
                {
                    CGID gr = RegisterGroup();
                    obj->PPhysicsShell()->RegisterToCLGroup(gr);
                }
            }
            if (ini && ini->section_exist("collide_parts"))
            {
                if (ini->line_exist("collide_parts", "small_object"))
                {
                    obj->PPhysicsShell()->SetSmall();
                }
                if (ini->line_exist("collide_parts", "ignore_small_objects"))
                {
                    obj->PPhysicsShell()->SetIgnoreSmall();
                }
            }
        }
    }
    return false;
}

void CPHSkeleton::Load(LPCSTR section) { m_existence_time = pSettings->r_u32(section, "remove_time") * 1000; }
void CPHSkeleton::Update(u32 dt)
{
    CPhysicsShellHolder* obj = PPhysicsShellHolder();
    CPhysicsShell* pPhysicsShell = obj->PPhysicsShell();
    if (pPhysicsShell && pPhysicsShell->isFractured()) //! ai().get_alife() &&
    {
        PHSplit();
    }

    if (b_removing && Device.dwTimeGlobal > m_remove_time &&
        //(Device.dwTimeGlobal-m_unsplit_time)*phTimefactor>remove_time&&
        m_unsplited_shels.empty())
    {
        obj->DestroyObject();
        b_removing = false;
    }
}
void CPHSkeleton::SaveNetState(NET_Packet& P)
{
    CPhysicsShellHolder* obj = PPhysicsShellHolder();
    CPhysicsShell* pPhysicsShell = obj->PPhysicsShell();
    IKinematics* K = smart_cast<IKinematics*>(obj->Visual());
    if (pPhysicsShell && pPhysicsShell->isActive())
        m_flags.set(CSE_PHSkeleton::flActive, pPhysicsShell->isEnabled());

    P.w_u8(m_flags.get());
    if (K)
    {
        P.w_u64(K->LL_GetBonesVisible().word(0));
        P.w_u16(K->LL_GetBoneRoot());
    }
    else
    {
        P.w_u64(u64(-1));
        P.w_u16(0);
    }
    /////////////////////////////
    Fvector min, max;

    min.set(F_MAX, F_MAX, F_MAX);
    max.set(-F_MAX, -F_MAX, -F_MAX);
    /////////////////////////////////////

    u16 bones_number = obj->PHGetSyncItemsNumber();
    for (u16 i = 0; i < bones_number; i++)
    {
        SPHNetState state;
        obj->PHGetSyncItem(i)->get_State(state);
        Fvector& p = state.position;
        if (p.x < min.x)
            min.x = p.x;
        if (p.y < min.y)
            min.y = p.y;
        if (p.z < min.z)
            min.z = p.z;

        if (p.x > max.x)
            max.x = p.x;
        if (p.y > max.y)
            max.y = p.y;
        if (p.z > max.z)
            max.z = p.z;
    }

    min.sub(2.f * EPS_L);
    max.add(2.f * EPS_L);

    P.w_vec3(min);
    P.w_vec3(max);

    P.w_u16(bones_number);

    for (u16 i = 0; i < bones_number; i++)
    {
        SPHNetState state;
        obj->PHGetSyncItem(i)->get_State(state);
        state.net_Save(P, min, max);
    }
}

// The entity keeps the pose: it is the one the object comes back with until the object says another.
void CPHSkeleton::RestoreNetState(CSE_PHSkeleton* po)
{
    VERIFY(po);
    if (!po->_flags.test(CSE_PHSkeleton::flSavedData))
        return;
    m_flags.set(CSE_PHSkeleton::flSavedData, FALSE);

    CPhysicsShellHolder* obj = PPhysicsShellHolder();
    const PHNETSTATE_VECTOR& saved_bones = po->saved_bones.bones;
    const u16 bones = obj->PHGetSyncItemsNumber();
    if (saved_bones.size() != bones)
        return; // saved as something else: a creature alive that has died since, another model

    if (obj->PPhysicsShell() && obj->PPhysicsShell()->isActive())
        obj->PPhysicsShell()->Disable();
    for (u16 bone = 0; bone < bones; ++bone)
        obj->PHGetSyncItem(bone)->set_State(saved_bones[bone]);
}

void CPHSkeleton::ClearUnsplited()
{
    auto i = m_unsplited_shels.begin(), e = m_unsplited_shels.end();
    for (; i != e; ++i)
    {
        i->first->Deactivate();
        xr_delete(i->first);
    }
    m_unsplited_shels.clear();
}

void CPHSkeleton::SpawnCopy()
{
    CSE_Abstract* D = F_entity_Create(g_struck_things->piece.c_str()); //*cNameSect()
    R_ASSERT(D);
    /////////////////////////////////////////////////////////////////////////////////////////////
    CSE_ALifePHSkeletonObject* l_tpALifePhysicObject = smart_cast<CSE_ALifePHSkeletonObject*>(D);
    R_ASSERT(l_tpALifePhysicObject);
    l_tpALifePhysicObject->_flags.set(CSE_PHSkeleton::flSpawnCopy, true);
    // SetNotNeedSave()
    /////////////////////////////////////////////////////////////////////////////////////////////
    InitServerObject(D);
    // Send
    NET_Packet P;
    D->Spawn_Write(P, TRUE);
    Level().Send(P);
    // Destroy
    F_entity_Destroy(D);
}
PHSHELL_PAIR_VECTOR new_shells;
void CPHSkeleton::PHSplit()
{
    u16 spawned = u16(m_unsplited_shels.size());
    PPhysicsShellHolder()->PPhysicsShell()->SplitProcess(m_unsplited_shels);
    u16 i = u16(m_unsplited_shels.size()) - spawned;
    for (; i; --i)
        SpawnCopy();
}

void CPHSkeleton::UnsplitSingle(CPHSkeleton* SO)
{
    if (0 == m_unsplited_shels.size())
        return; //. hack
    CPhysicsShellHolder* obj = PPhysicsShellHolder();
    CPhysicsShellHolder* O = SO->PPhysicsShellHolder();
    VERIFY2(m_unsplited_shels.size(), "NO_SHELLS !!");
    VERIFY2(!O->m_pPhysicsShell, "this has shell already!!!");
    CPhysicsShell* newPhysicsShell = m_unsplited_shels.front().first;
    O->m_pPhysicsShell = newPhysicsShell;
    VERIFY(_valid(newPhysicsShell->mXFORM));
    IKinematics* newKinematics = smart_cast<IKinematics*>(O->Visual());
    IKinematics* pKinematics = smart_cast<IKinematics*>(obj->Visual());

    const gore::Cut cut = gore::Cut::of(m_unsplited_shels.front().second);
    const u16 split_bone = cut.bone;
    const BoneSet whole = pKinematics->LL_GetBonesVisible();
    // The bone of a finger goes on moving those that are left on it.
    if (!cut.finger)
        pKinematics->LL_SetBoneVisible(split_bone, FALSE, TRUE);

    pKinematics->CalculateBones_Invalidate();
    pKinematics->CalculateBones(TRUE);

    const BoneSet kept = pKinematics->LL_GetBonesVisible(),
                  parted = cut.finger ? gore::branch(*pKinematics, split_bone) : whole - kept;
    VERIFY(!kept.empty() && !parted.empty());

    // Their bodies are the piece's from now on and may be gone before this one is.
    if (!cut.finger)
        parted.for_each([&](const u16 bone) { pKinematics->LL_GetBoneInstance(bone).unlink_body(); });

    newKinematics->LL_SetBoneRoot(split_bone);
    newKinematics->LL_SetBonesVisible(parted);

    newKinematics->CalculateBones_Invalidate();
    newKinematics->CalculateBones(TRUE);

    newPhysicsShell->set_Kinematics(newKinematics);
    VERIFY(_valid(newPhysicsShell->mXFORM));
    newPhysicsShell->ResetCallbacks(split_bone);
    VERIFY(_valid(newPhysicsShell->mXFORM));

    newPhysicsShell->ObjectInRoot().identity();

    if (!newPhysicsShell->isEnabled())
        O->processing_deactivate();
    newPhysicsShell->set_PhysicsRefObject(O);

    m_unsplited_shels.erase(m_unsplited_shels.begin());
    O->setVisible(TRUE);
    O->setEnabled(TRUE);

    if (m_gore && m_gore->flesh() && SO->m_gore)
    {
        newPhysicsShell->InterpolateGlobalTransform(&O->XFORM());
        newKinematics->CalculateBones_Invalidate();
        newKinematics->CalculateBones(TRUE);
        m_gore->part(cut, *SO->m_gore);
        return;
    }
    SO->CopySpawnInit();
    CopySpawnInit();
    VERIFY3(CheckObjectSize(pKinematics), O->cNameVisual().c_str(), "Object unsplit whith no size");
    VERIFY3(CheckObjectSize(newKinematics), O->cNameVisual().c_str(), "Object unsplit whith no size");
}

void CPHSkeleton::CopySpawnInit()
{
    if (ReadyForRemove())
        SetAutoRemove(m_existence_time);
}

void CPHSkeleton::SetAutoRemove(u32 time)
{
    b_removing = true;
    m_remove_time = Device.dwTimeGlobal + iFloor(time / phTimefactor);
    SetNotNeedSave();
    PPhysicsShellHolder()->SheduleRegister();
}

static bool removable; // for RecursiveBonesCheck
void CPHSkeleton::RecursiveBonesCheck(u16 id)
{
    if (!removable)
        return;
    CPhysicsShellHolder* obj = PPhysicsShellHolder();
    IKinematics* K = smart_cast<IKinematics*>(obj->Visual());
    CBoneData& BD = K->LL_GetData(u16(id));
    //////////////////////////////////////////
    if (K->LL_GetBoneVisible(id) && !(BD.shape.flags.is(SBoneShape::sfRemoveAfterBreak)))
    {
        removable = false;
        return;
    }
    ///////////////////////////////////////////////
    for (vecBonesIt it = BD.children.begin(); BD.children.end() != it; ++it)
    {
        RecursiveBonesCheck((*it)->GetSelfID());
    }
}
bool CPHSkeleton::ReadyForRemove()
{
    removable = true;
    CPhysicsShellHolder* obj = PPhysicsShellHolder();
    RecursiveBonesCheck(smart_cast<IKinematics*>(obj->Visual())->LL_GetBoneRoot());
    return removable;
}
void CPHSkeleton::InitServerObject(CSE_Abstract* D)
{
    CPhysicsShellHolder* obj = PPhysicsShellHolder();
    CSE_ALifeDynamicObject* l_tpALifeDynamicObject = smart_cast<CSE_ALifeDynamicObject*>(D);
    R_ASSERT(l_tpALifeDynamicObject);
    CSE_ALifePHSkeletonObject* l_tpALifePhysicObject = smart_cast<CSE_ALifePHSkeletonObject*>(D);
    R_ASSERT(l_tpALifePhysicObject);

    l_tpALifePhysicObject->m_tGraphID = obj->ai_location().game_vertex_id();
    l_tpALifeDynamicObject->m_tNodeID = obj->ai_location().level_vertex_id();
    l_tpALifePhysicObject->set_visual(obj->cNameVisual().c_str());

    l_tpALifePhysicObject->source_id = u16(obj->ID());
    l_tpALifePhysicObject->startup_animation = m_startup_anim;
    D->s_name = g_struck_things->piece; //*cNameSect()
    D->set_name_replace("");
    D->s_RP = 0xff;
    D->ID = 0xffff;
    D->ID_Parent = 0xffff; // u16(ID());//
    D->ID_Phantom = 0xffff;
    D->o_Position = obj->Position();
    if (ai().get_alife())
        l_tpALifeDynamicObject->m_tGraphID = ai().game_graph().current_level_vertex();
    else
        l_tpALifeDynamicObject->m_tGraphID = 0xffff;
    obj->XFORM().getHPB(D->o_Angle);
    D->s_flags.assign(M_SPAWN_OBJECT_LOCAL);
    D->RespawnTime = 0;
}

void CPHSkeleton::SetNotNeedSave() { m_flags.set(CSE_PHSkeleton::flNotSave, TRUE); }
