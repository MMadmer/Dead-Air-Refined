#include "StdAfx.h"

#include "PHShell.h"

#include "IPhysicsShellHolder.h"
#include "MathUtils.h"
#include "PHElement.h"
#include "PHFracture.h"
#include "PHJointDestroyInfo.h"
#include "PHShellBuildJoint.h"
#include "PHShellSplitter.h"
#include "PHVehicle.h"
#include "PHWorld.h"
#include "PhysicsShellAnimator.h"
#include "phvalide.h"
#include "Solver/SolverWorld.h"

#include "Common/Noncopyable.hpp"
#include "Include/xrRender/Kinematics.h"
#include "xrCDB/xr_area.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrCore/Memory/Scratch.h"

#include <algorithm>
#include <ranges>

CPHShell::~CPHShell()
{
    m_pKinematics = nullptr;
    VERIFY(!isActive());

    for (auto& it : elements)
        xr_delete(it);
    elements.clear();

    for (auto& it : joints)
        xr_delete(it);
    joints.clear();

    if (m_spliter_holder)
        xr_delete(m_spliter_holder);
    for (auto& [shell, number] : m_cut_off)
    {
        shell->Deactivate();
        xr_delete(shell);
    }
}
CPHShell::CPHShell() { m_pKinematics = nullptr; }

void CPHShell::start_updates()
{
    if (CPHUpdateObject::IsActive())
        return;
    CPHUpdateObject::Activate();
    vis_update_activate();
}

void CPHShell::stop_updates()
{
    if (!CPHUpdateObject::IsActive())
        return;
    CPHUpdateObject::Deactivate();
    vis_update_deactivate();
}

void CPHShell::EnableObject()
{
    start_updates();
    if (m_spliter_holder)
        m_spliter_holder->Activate();
}
void CPHShell::DisableObject()
{
    if (IPhysicsShellHolder* ref_object = PhysicsRefObject())
        ref_object->on_physics_disable();

    stop_updates();
    if (m_spliter_holder)
        m_spliter_holder->Deactivate();
    if (m_flags.test(flRemoveCharacterCollisionAfterDisable))
        DisableCharacterCollision();
}
void CPHShell::Disable()
{
    DisableObject();
    for (auto& it : elements)
        it->Disable();
}
void CPHShell::DisableCollision()
{
    change_contact_rules([](SPHContactRules& rules) { rules.alone = true; });
}
void CPHShell::EnableCollision()
{
    change_contact_rules([](SPHContactRules& rules) { rules.alone = false; });
}

void CPHShell::vis_update_activate()
{
    ++m_active_count;
    IPhysicsShellHolder* ref_object = PhysicsRefObject();
    if (ref_object && m_active_count > 0)
    {
        m_active_count = 0;
        ref_object->ObjectProcessingActivate();
    }
}

void CPHShell::vis_update_deactivate() { --m_active_count; }
void CPHShell::setDensity(float M)
{

    for (auto& it : elements)
        it->setDensity(M);
}

void CPHShell::setMass(float M)
{
    float volume = 0.f;
    for (auto& it : elements)
        volume += it->getVolume();

    for (auto& it : elements)
        it->setMass(it->getVolume() / volume * M);
}

void CPHShell::setMass1(float M)
{
    for (auto& it : elements)
        it->setMass(M / elements.size());
}

float CPHShell::getMass()
{
    float m = 0.f;

    for (auto& it : elements)
        m += it->getMass();

    return m;
}

float CPHShell::getVolume()
{
    float v = 0.f;

    for (auto& it : elements)
        v += it->getVolume();

    return v;
}

float CPHShell::getDensity() { return getMass() / getVolume(); }
void CPHShell::PhDataUpdate(float step)
{
    for (auto& it : elements)
        it->PhDataUpdate(step);
    if (std::ranges::none_of(elements, [](const CPHElement* element) { return element->isEnabled(); }))
        DisableObject();
    if (PhOutOfBoundaries(elements.front()->mass_Center()))
        Disable();
}

void CPHShell::PhTune(float step)
{
    for (auto& it : elements)
        it->PhTune(step);
}

void CPHShell::Update()
{
    if (!isActive())
        return;
    if (m_flags.test(flActivating))
        m_flags.set(flActivating, false);

    for (auto& it : elements)
        it->Update();

    mXFORM.set(elements.front()->mXFORM);
    VERIFY2(_valid(mXFORM), "invalid position in update");
}

void CPHShell::applyForce(const Fvector& dir, float val)
{
    if (!isActive())
        return;
    val /= getMass();
    for (auto& it : elements)
        it->applyForce(dir, val * it->getMass());
    EnableObject();
};
void CPHShell::applyForce(float x, float y, float z)
{
    Fvector dir;
    dir.set(x, y, z);
    float val = dir.magnitude();
    if (!fis_zero(val))
    {
        dir.mul(1.f / val);
        applyForce(dir, val);
    }
};
void CPHShell::applyImpulse(const Fvector& dir, float val)
{
    if (!isActive())
        return;
    elements.front()->applyImpulse(dir, val);
    EnableObject();
};
void CPHShell::applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val)
{
    if (!isActive())
        return;
    elements.front()->applyImpulseTrace(pos, dir, val, 0);
    EnableObject();
}

void CPHShell::applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id)
{
    if (!isActive())
        return;
    VERIFY(m_pKinematics);
    IBoneBody* body = m_pKinematics->LL_GetBoneInstance(id).body();
    if (!body)
        return;

    static_cast<CPhysicsElement*>(body)->applyImpulseTrace(pos, dir, val, id);
    EnableObject();
}

CPhysicsElement* CPHShell::get_Element(const shared_str& bone_name)
{
    VERIFY(m_pKinematics);
    return get_Element(m_pKinematics->LL_BoneID(bone_name));
}
CPhysicsElement* CPHShell::get_Element(LPCSTR bone_name) { return get_Element((const shared_str&)(bone_name)); }
CPhysicsElement* CPHShell::get_ElementByStoreOrder(u16 num)
{
    R_ASSERT2(num < elements.size(), "argument is out of range");
    return cast_PhysicsElement(elements[num]);
}
const CPhysicsElement* CPHShell::get_ElementByStoreOrder(u16 num) const
{
    R_ASSERT2(num < elements.size(), "argument is out of range");
    return cast_PhysicsElement(elements[num]);
}
CPHSynchronize* CPHShell::get_ElementSync(u16 element) { return smart_cast<CPHSynchronize*>(elements[element]); }
CPhysicsElement* CPHShell::get_PhysicsParrentElement(u16 bone_id)
{
    VERIFY(PKinematics());
    CPhysicsElement* E = get_Element(bone_id);
    u16 bid = bone_id;
    while (!E && bid != PKinematics()->LL_GetBoneRoot())
    {
        CBoneData& bd = PKinematics()->LL_GetData(bid);
        bid = bd.GetParentID();
        E = get_Element(bid);
    }
    return E;
}

CPhysicsElement* CPHShell::get_Element(u16 bone_id)
{
    if (m_pKinematics && isActive())
    {
        const CBoneInstance& instance = m_pKinematics->LL_GetBoneInstance(bone_id);
        if (instance.body_moves_it())
            return static_cast<CPhysicsElement*>(instance.body());
    }

    for (auto& it : elements)
        if (it->m_SelfID == bone_id)
            return static_cast<CPhysicsElement*>(it);
    return nullptr;
}

CPhysicsJoint* CPHShell::get_Joint(u16 bone_id)
{
    for (auto& it : joints)
        if (it->BoneID() == bone_id)
            return static_cast<CPhysicsJoint*>(it);
    return nullptr;
}
CPhysicsJoint* CPHShell::get_Joint(const shared_str& bone_name)
{
    VERIFY(m_pKinematics);
    return get_Joint(m_pKinematics->LL_BoneID(bone_name));
}

CPhysicsJoint* CPHShell::get_Joint(LPCSTR bone_name) { return get_Joint((const shared_str&)bone_name); }
CPhysicsJoint* CPHShell::get_JointByStoreOrder(u16 num)
{
    R_ASSERT(num < joints.size());
    return (CPhysicsJoint*)joints[num];
}

u16 CPHShell::get_JointsNumber() { return u16(joints.size()); }
void CPHShell::SetTransform(const Fmatrix& m0)
{
    mXFORM.set(m0);
    for (auto& it : elements)
        it->SetTransform(m0);
}

void CPHShell::Enable()
{
    if (!isActive())
        return;

    for (auto& it : elements)
    {
        it->Enable();
    }
    EnableObject();
}

void CPHShell::set_PhysicsRefObject(IPhysicsShellHolder* ref_object)
{
    if (elements.empty())
        return;
    if (elements.front()->PhysicsRefObject() == ref_object)
        return;

    for (auto& it : elements)
        it->set_PhysicsRefObject(ref_object);
    meet_doors();
}

// A door stops what is thrown, and the actor.
void CPHShell::meet_doors()
{
    const bool thrown = m_flags.test(flThrown);
    const bool held = thrown || (PhysicsRefObject() && PhysicsRefObject()->IsActor());
    change_contact_rules([thrown, held](SPHContactRules& rules) {
        rules.thrown = thrown;
        rules.held_by_doors = held;
    });
}

void CPHShell::SetThrown()
{
    m_flags.set(flThrown, TRUE);
    meet_doors();
}

void CPHShell::set_ContactCallback(ContactCallbackFun* callback)
{
    for (auto& it : elements)
        it->set_ContactCallback(callback);
}

void CPHShell::add_ContactEvent(ContactEventFun* listener)
{
    for (CPHElement* element : elements)
        element->add_ContactEvent(listener);
}

void CPHShell::remove_ContactEvent(ContactEventFun* listener)
{
    for (CPHElement* element : elements)
        element->remove_ContactEvent(listener);
}

void CPHShell::forget_contact_rules()
{
    for (CPHElement* element : elements)
        element->forget_contact_rules();
}

void CPHShell::SetMaterial(LPCSTR m)
{
    for (auto& it : elements)
        it->SetMaterial(m);
}

void CPHShell::SetMaterial(u16 m)
{
    for (auto& it : elements)
        it->SetMaterial(m);
}

void CPHShell::get_LinearVel(Fvector& velocity) const { elements.front()->get_LinearVel(velocity); }
void CPHShell::get_AngularVel(Fvector& velocity) const { elements.front()->get_AngularVel(velocity); }
void CPHShell::set_LinearVel(const Fvector& velocity)
{
    for (auto& it : elements)
        it->set_LinearVel(velocity);
}

void CPHShell::set_AngularVel(const Fvector& velocity)
{
    for (auto& it : elements)
        it->set_AngularVel(velocity);
}

void CPHShell::TransformPosition(const Fmatrix& form)
{
    for (auto& it : elements)
        it->TransformPosition(form);
}

void CPHShell::SetGlTransformDynamic(const Fmatrix& form)
{
    VERIFY(isActive());
    VERIFY(_valid(form));
    Fmatrix current, replace;
    GetGlobalTransformDynamic(&current);
    current.invert();
    replace.mul(form, current);
    TransformPosition(replace);
}
// Every element gives the share `k` of its mass and inertia away, and each gets as much of what is given back.
void CPHShell::SmoothElementsInertia(float k)
{
    Solver::Mass shared{0.f};
    const auto take_share = [](Solver::Mass& to, const Solver::Mass& of, float share) {
        to.amount += of.amount * share;
        to.inertia.i.mad(of.inertia.i, share);
        to.inertia.j.mad(of.inertia.j, share);
        to.inertia.k.mad(of.inertia.k, share);
    };
    for (CPHElement* element : elements)
        take_share(shared, element->Mass(), k / float(elements.size()));

    for (CPHElement* element : elements)
    {
        Solver::Mass smooth{0.f, element->Mass().center};
        take_share(smooth, element->Mass(), 1.f - k);
        take_share(smooth, shared, 1.f);
        element->SetMass(smooth);
    }
}

static BONE_P_MAP* spGetingMap = nullptr;
void CPHShell::build_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map)
{
    VERIFY(K);
    m_pKinematics = K;
    spGetingMap = p_geting_map;
    if (!m_spliter_holder)
        m_spliter_holder = xr_new<CPHShellSplitterHolder>(this);
    bool vis_check = false;
    AddElementRecursive(nullptr, m_pKinematics->LL_GetBoneRoot(), Fidentity, 0, &vis_check);
    if (m_spliter_holder->isEmpty())
        ClearBreakInfo();
}

void CPHShell::preBuild_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map)
{
    VERIFY(K);
    m_pKinematics = K;
    spGetingMap = p_geting_map;
    if (!m_spliter_holder)
        m_spliter_holder = xr_new<CPHShellSplitterHolder>(this);
    bool vis_check = false;
    AddElementRecursive(nullptr, m_pKinematics->LL_GetBoneRoot(), Fidentity, 0, &vis_check);
    // R_ASSERT2(elements.front()->numberOfGeoms(),"No physics shapes was assigned for model or no shapes in main
    // root bone!!!");
    if (m_spliter_holder->isEmpty())
        ClearBreakInfo();
    m_pKinematics = nullptr;
}
void CPHShell::ClearBreakInfo()
{
    for (auto& it : elements)
        it->ClearDestroyInfo();

    for (auto& it : joints)
        it->ClearDestroyInfo();
    xr_delete(m_spliter_holder);
}

ICF bool no_physics_shape(const SBoneShape& shape)
{
    return shape.type == SBoneShape::stNone || shape.flags.test(SBoneShape::sfNoPhysics);
}

static bool all_rigid(const IBoneData& bone)
{
    if (bone.get_IK_data().type != jtRigid)
        return false;
    for (u16 i = 0; i < bone.GetNumChildren(); ++i)
        if (!all_rigid(bone.GetChild(i)))
            return false;
    return true;
}

// The skeleton begins with a hand or the like: only one that has been cut off does.
static bool is_end(const IBoneData& bone)
{
    return bone.GetParentID() != BI_NONE && !bone.get_IK_data().ik_flags.test(SJointIKData::flBreakable) &&
        all_rigid(bone) && branch_box(bone).is_valid();
}

CPHElement* CPHShell::add_end(const IBoneData& bone, const Fbox& form)
{
    constexpr float thinnest = 0.015f, density = 700.f, lightest = 0.05f;
    auto* const element = static_cast<CPHElement*>(P_create_Element());
    element->m_SelfID = bone.GetSelfID();
    const u16 material = bone.get_game_mtl_idx();
    element->SetMaterial(material != u16(-1) ? material : GMLib.GetMaterialIdx(bone.GetMaterialName().c_str()));
    Fobb box;
    box.m_rotate.identity();
    form.get_CD(box.m_translate, box.m_halfsize);
    box.m_halfsize.max(Fvector{thinnest, thinnest, thinnest});
    element->add_Box(box);
    element->last_shape()->set_bone(element->m_SelfID);
    element->setMass(std::max(density * element->getVolume(), lightest));
    // What is so light would be pressed through the ground by a body that lies on it.
    element->set_contact_rules({.alone = true});
    add_Element(element);
    return element;
}

void CPHShell::AddElementRecursive(
    CPhysicsElement* root_e, u16 id, Fmatrix global_parent, u16 element_number, bool* vis_check)
{
    /////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

    /////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////

    const IBoneData& bone_data = m_pKinematics->GetBoneData(u16(id));
    const SJointIKData& joint_data = bone_data.get_IK_data();
    Fmatrix fm_position;
    fm_position.set(bone_data.get_bind_transform());
    fm_position.mulA_43(global_parent);
    const bool no_visible = !m_pKinematics->LL_GetBoneVisible(id);
    bool lvis_check = false;
    if (no_visible)
    {
        u16 num_children = bone_data.GetNumChildren();
        for (u16 i = 0; i < num_children; ++i)
            AddElementRecursive(root_e, bone_data.GetChild(i).GetSelfID(), fm_position, element_number, &lvis_check);

        return;
    }

    if (!root_e && id == m_pKinematics->LL_GetBoneRoot() && is_end(bone_data))
    {
        add_end(bone_data, branch_box(bone_data))->mXFORM.set(fm_position);
        return;
    }

    CPHElement* E = nullptr;
    CPhysicsJoint* J = nullptr;
    bool breakable = joint_data.ik_flags.test(SJointIKData::flBreakable) && root_e &&
        !(no_physics_shape(bone_data.get_shape()) && joint_data.type == jtRigid);

    ///////////////////////////////////////////////////////////////
    lvis_check = (check_obb_sise(bone_data.get_obb()));

    bool* arg_check = vis_check;
    if (breakable || !root_e) //.
    {
        arg_check = &lvis_check;
    }
    else
    {
        *vis_check = *vis_check || lvis_check;
    }
    /////////////////////////////////////////////////////////////////////

    bool element_added = false; // set true when if elemen created and added by this call
    u16 splitter_position = 0;
    u16 fracture_num = u16(-1);

    if (!no_physics_shape(bone_data.get_shape()) || !root_e) //
    {
        if (joint_data.type == jtRigid && root_e) //
        {
            Fmatrix vs_root_position;
            vs_root_position.set(root_e->mXFORM);
            vs_root_position.invert();
            vs_root_position.mulB_43(fm_position);

            E = static_cast<CPHElement*>(root_e);
            if (breakable)
            {
                CPHFracture fracture;
                fracture.m_bone_id = id;
                fracture.m_start_geom_num = E->numberOfGeoms();
                fracture.m_end_geom_num = u16(-1);
                fracture.m_start_el_num = u16(elements.size());
                fracture.m_start_jt_num = u16(joints.size());
                fracture.MassSetFirst(E->Mass());
                VERIFY(u16(-1) != fracture.m_start_geom_num);
                fracture.m_break_force = joint_data.break_force;
                fracture.m_break_torque = joint_data.break_torque;
                root_e->add_Shape(bone_data.get_shape(), vs_root_position);
                root_e->add_Mass(bone_data.get_shape(), vs_root_position, bone_data.get_center_of_mass(),
                    bone_data.get_mass(), &fracture);

                fracture_num = E->setGeomFracturable(fracture);
            }
            else
            {
                root_e->add_Shape(bone_data.get_shape(), vs_root_position);
                root_e->add_Mass(
                    bone_data.get_shape(), vs_root_position, bone_data.get_center_of_mass(), bone_data.get_mass());
            }

        }
        else //
        {
            E = static_cast<CPHElement*>(P_create_Element());
            E->m_SelfID = id;
            E->mXFORM.set(fm_position);
            u16 mtlIndex = bone_data.get_game_mtl_idx();
            if (mtlIndex == u16(-1))
                mtlIndex = GMLib.GetMaterialIdx(bone_data.GetMaterialName().c_str());
            E->SetMaterial(mtlIndex);
            E->set_ParentElement(root_e);
            if (!no_physics_shape(bone_data.get_shape()))
            {
                E->add_Shape(bone_data.get_shape());
                E->setMassMC(bone_data.get_mass(), bone_data.get_center_of_mass());
            }
            element_number = u16(elements.size());
            add_Element(E);
            element_added = true;

            if (root_e)
            {
                J = BuildJoint(bone_data, root_e, E);
                if (J)
                {
                    // J->SetForceAndVelocity(joint_data.friction);//joint_data.friction
                    SetJointRootGeom(root_e, J);
                    J->SetBoneID(id);
                    add_Joint(J);
                    if (breakable)
                    {
                        setEndJointSplitter();
                        J->SetBreakable(joint_data.break_force);
                    }
                }
            }
            if (m_spliter_holder)
            {
                splitter_position = u16(m_spliter_holder->m_splitters.size());
            }
        }
    }
    else
    {
        E = static_cast<CPHElement*>(root_e);
    }

    if (!no_physics_shape(bone_data.get_shape()))
    {
        if (CPHElementShape* added = E->last_shape())
        {
            added->set_bone(id);
            added->set_flags(bone_data.get_shape().flags);
        }
    }
    VERIFY(!E->last_shape() || E->last_shape()->bone() != BI_NONE);
    if (m_spliter_holder && E->has_geoms())
        m_spliter_holder->AddToGeomMap(std::make_pair(id, E->last_shape()));

    if (spGetingMap)
    {
        const auto c_iter = spGetingMap->find(id);
        if (spGetingMap->end() != c_iter)
        {
            c_iter->second.joint = J;
            c_iter->second.element = E;
        }
    }

    u16 num_children = bone_data.GetNumChildren();
    for (u16 i = 0; i < num_children; ++i)
        AddElementRecursive(E, bone_data.GetChild(i).GetSelfID(), fm_position, element_number, arg_check);
    /////////////////////////////////////////////////////////////////////////////////////
    if (breakable)
    {
        if (joint_data.type == jtRigid)
        {
            CPHFracture& fracture = E->Fracture(fracture_num);
            fracture.m_bone_id = id;
            fracture.m_end_geom_num = E->numberOfGeoms();
            fracture.m_end_el_num = u16(elements.size()); // just after this el = current+1
            fracture.m_end_jt_num = u16(joints.size()); // current+1
        }
        else
        {
            if (J)
            {
                J->JointDestroyInfo()->m_end_element = u16(elements.size());
                J->JointDestroyInfo()->m_end_joint = u16(joints.size());
            }
        }
    }

    if (element_added && E->isBreakable())
        setElementSplitter(element_number, splitter_position);
}

void CPHShell::ResetCallbacks(u16 id) { ResetCallbacksRecursive(id, u16(-1)); }
void CPHShell::ResetCallbacksRecursive(u16 id, u16 element)
{
    CBoneInstance& B = m_pKinematics->LL_GetBoneInstance(u16(id));
    const IBoneData& bone_data = m_pKinematics->GetBoneData(u16(id));

    if (m_pKinematics->LL_GetBoneVisible(id))
    {
        const auto own = std::ranges::find(elements, id, [](const CPHElement* body) { return body->m_SelfID; });
        if (own != elements.end())
            element = u16(own - elements.begin());
        R_ASSERT2(element < elements.size(), "Out of elements!!");
        B.link_body(elements[element], own != elements.end() ? BodyLink::Driving : BodyLink::Carried);
    }

    u16 num_children = bone_data.GetNumChildren();
    for (u16 i = 0; i < num_children; ++i)
        ResetCallbacksRecursive(bone_data.GetChild(i).GetSelfID(), element);
}

void CPHShell::EnabledCallbacks(BOOL val)
{
    if (val)
    {
        SetCallbacks();
        // The elements stand where the bones are already.
        for (auto& it : elements)
            m_pKinematics->LL_GetBoneInstance(it->m_SelfID).link_body(it, BodyLink::Driving);
    }
    else
        ZeroCallbacks();
}

template <typename T>
void for_each_bone_id(IKinematics& K, const T& op)
{
    u16 bn = K.LL_BoneCount();
    for (u16 i = 0; i < bn; ++i)
        op(i);
}

CPHElement* get_physics_parent(IKinematics& k, u16 id)
{
    VERIFY(BI_NONE != id);

    while (true)
    {
        CBoneInstance& B = k.LL_GetBoneInstance(u16(id));
        const IBoneData& bone_data = k.GetBoneData(u16(id));
        if (B.body())
            return cast_PHElement(static_cast<CPhysicsElement*>(B.body()));

        if (k.LL_GetBoneRoot() == id)
            return nullptr;

        id = bone_data.GetParentID();

        if (BI_NONE == id)
            return nullptr;
    }
}
void CPHShell::SetCallbacks()
{
    struct set_bone_callback
    {
        void operator()(CPHElement* e) { e->SetBoneCallback(); }
    };
    std::for_each(elements.begin(), elements.end(), set_bone_callback());

    struct set_bone_reference : private Noncopyable
    {
        IKinematics& K;
        set_bone_reference(IKinematics& K_) : K(K_) {}
        void operator()(u16 id) const
        {
            CBoneInstance& bi = K.LL_GetBoneInstance(id);
            if (!bi.body_moves_it())
            {
                CPHElement* root_e = get_physics_parent(K, id);
                if (root_e && K.LL_GetBoneVisible(id))
                    bi.link_body(root_e, BodyLink::Carried);
            }
        }
    };
    for_each_bone_id(*PKinematics(), set_bone_reference(*PKinematics()));

}

void CPHShell::ZeroCallbacks()
{
    if (m_pKinematics)
        ZeroCallbacksRecursive(m_pKinematics->LL_GetBoneRoot());
}
void CPHShell::ZeroCallbacksRecursive(u16 id)
{
    const IBoneData& bone_data = m_pKinematics->GetBoneData(u16(id));
    m_pKinematics->LL_GetBoneInstance(id).unlink_body();
    u16 num_children = bone_data.GetNumChildren();
    for (u16 i = 0; i < num_children; ++i)
        ZeroCallbacksRecursive(bone_data.GetChild(i).GetSelfID());
}
void CPHShell::set_DynamicLimits(float l_limit, float w_limit)
{
    for (auto& it : elements)
        it->set_DynamicLimits(l_limit, w_limit);
}

void CPHShell::set_DynamicScales(float l_scale /* =default_l_scale */, float w_scale /* =default_w_scale */)
{
    for (auto& it : elements)
        it->set_DynamicScales(l_scale, w_scale);
}

void CPHShell::set_DisableParams(const SAllDDOParams& params)
{
    for (auto& it : elements)
        it->set_DisableParams(params);
}

void CPHShell::UpdateRoot()
{
    auto element = elements.front();
    if (!element->isFullActive())
        return;

    element->InterpolateGlobalTransform(&mXFORM);
}

void CPHShell::InterpolateGlobalTransform(Fmatrix* m)
{
    for (auto& it : elements)
        it->follow_body();

    m->set(root_element().mXFORM);

    m->mulB_43(m_object_in_root);

    mXFORM.set(*m);

    VERIFY2(_valid(*m), "not valide transform");

    IPhysicsShellHolder* ref_object = elements.front()->PhysicsRefObject();
    if (ref_object && m_active_count < 0)
    {
        ref_object->ObjectProcessingDeactivate();
        ref_object->ObjectSpatialMove();
        m_active_count = 0;
    }
}

void CPHShell::GetGlobalTransformDynamic(Fmatrix* m)
{
    for (const auto& it : elements)
        it->GetGlobalTransformDynamic(&it->mXFORM);
    m->set(elements.front()->mXFORM);

    m->mulB_43(m_object_in_root);
    mXFORM.set(*m);

    VERIFY2(_valid(*m), "not valide transform");
}
void CPHShell::InterpolateGlobalPosition(Fvector* v)
{
    elements.front()->InterpolateGlobalPosition(v);

    v->add(m_object_in_root.c);

    VERIFY2(_valid(*v), "not valide result position");
}

void CPHShell::GetGlobalPositionDynamic(Fvector* v)
{
    elements.front()->GetGlobalPositionDynamic(v);
    VERIFY2(_valid(*v), "not valide result position");
}

void CPHShell::ObjectToRootForm(const Fmatrix& form)
{
    Fmatrix M;
    M.mul(m_object_in_root, Fmatrix().translate(Fvector().invert(elements.front()->local_mass_Center())));
    M.invert();
    mXFORM.mul(form, M);
    VERIFY2(_valid(form), "not valide transform");
}

CPhysicsElement* CPHShell::NearestToPoint(const Fvector& point, NearestToPointCallback* cb /*=0*/)
{
    auto i = elements.begin();
    auto e = elements.end();
    float min_distance = flt_max;
    CPHElement* nearest_element = nullptr;
    for (; i != e; ++i)
    {
        Fvector tmp;
        float distance;
        if (cb && !(*cb)(*i))
            continue;
        (*i)->GetGlobalPositionDynamic(&tmp);
        tmp.sub(point);
        distance = tmp.magnitude();
        if (distance < min_distance)
        {
            min_distance = distance;
            nearest_element = *i;
        }
    }
    return nearest_element;
}
CPHVehicle& CPHShell::go_on_wheels(const Fmatrix& object, std::span<const SPHWheelDesc> wheels)
{
    VERIFY(isActive());
    m_vehicle.reset();
    m_vehicle = std::make_unique<CPHVehicle>(*this, object, wheels);
    return *m_vehicle;
}

void CPHShell::leaves_vehicle(u16 from, u16 to)
{
    if (!m_vehicle)
        return;
    if (from == 0 && to > 0)
        m_vehicle.reset();
    else
        for (u16 i = from; i < to; ++i)
            m_vehicle->let_go(*elements[i]);
}

void CPHShell::PassEndElements(u16 from, u16 to, CPHShell* dest)
{
    leaves_vehicle(from, to);
    auto i_from = elements.begin() + from, e = elements.begin() + to;
    if (from != to)
    {
        if (!dest->elements.empty())
            (*i_from)->set_ParentElement(dest->elements.back());
        else
            (*i_from)->set_ParentElement(nullptr);
    }
    for (auto i = i_from; i != e; ++i)
    {
        VERIFY(_valid(dest->mXFORM));
        (*i)->SetShell(dest);
    }
    dest->elements.insert(dest->elements.end(), i_from, e);
    elements.erase(i_from, e);
}

void CPHShell::PassEndJoints(u16 from, u16 to, CPHShell* dest)
{
    auto i_from = joints.begin() + from, e = joints.begin() + to;
    auto i = i_from;
    for (; i != e; ++i)
    {
        (*i)->SetShell(dest);
    }
    dest->joints.insert(dest->joints.end(), i_from, e);
    joints.erase(i_from, e);
}

void CPHShell::DeleteJoint(u16 joint)
{
    joints[joint]->Deactivate();
    xr_delete(joints[joint]);
    joints.erase(joints.begin() + joint);
}

void CPHShell::setElementSplitter(u16 element_number, u16 splitter_position)
{
    AddSplitter(CPHShellSplitter::splElement, element_number, element_number - 1, splitter_position);
}
void CPHShell::AddSplitter(CPHShellSplitter::EType type, u16 element, u16 joint)
{
    if (!m_spliter_holder)
        m_spliter_holder = xr_new<CPHShellSplitterHolder>(this);
    m_spliter_holder->AddSplitter(type, element, joint);
}

void CPHShell::AddSplitter(CPHShellSplitter::EType type, u16 element, u16 joint, u16 position)
{
    if (!m_spliter_holder)
        m_spliter_holder = xr_new<CPHShellSplitterHolder>(this);
    m_spliter_holder->AddSplitter(type, element, joint, position);
}
void CPHShell::setEndJointSplitter()
{
    if (!joints.back()->JointDestroyInfo()) // setting joint breacable supposed before adding splitter. Need only one
        // splitter for a joint
        AddSplitter(CPHShellSplitter::splJoint, u16(elements.size() - 1), u16(joints.size() - 1));
}

bool CPHShell::isBreakable() { return (m_spliter_holder && !m_spliter_holder->IsUnbreakable()); }
bool CPHShell::isFractured()
{
    return !m_cut_off.empty() || (m_spliter_holder && m_spliter_holder->Breaked());
}

bool CPHShell::BreakJoint(u16 bone)
{
    const auto found = std::ranges::find(joints, bone, [](CPHJoint* joint) { return joint->BoneID(); });
    if (found == joints.end())
        return false;
    CPHJoint* const joint = *found;
    const auto index_of = [this](CPhysicsElement* element) {
        return u16(std::ranges::find(elements, cast_PHElement(element)) - elements.begin());
    };
    const u16 number = u16(found - joints.begin()), element = index_of(joint->PSecond_element());

    if (!joint->JointDestroyInfo())
    {
        joint->SetBreakable(flt_max);
        // The parts stand in the order of the skeleton, a parent before what hangs on it: a branch is one row of them, and
        // so are its joints. A part of the kind jtNone has no joint.
        u16 end_element = element + 1, end_joint = number + 1;
        const auto within = [&](CPhysicsElement* part) {
            const u16 at = index_of(part);
            return at >= element && at < end_element;
        };
        while (end_element < elements.size() && within(elements[end_element]->ParentElement()))
            ++end_element;
        while (end_joint < joints.size() && within(joints[end_joint]->PSecond_element()))
            ++end_joint;
        joint->JointDestroyInfo()->m_end_element = end_element;
        joint->JointDestroyInfo()->m_end_joint = end_joint;

        if (!m_spliter_holder)
            m_spliter_holder = xr_new<CPHShellSplitterHolder>(this);
        SPLITTER_STORAGE& splitters = m_spliter_holder->m_splitters;
        const auto after = std::ranges::find_if(splitters, [&](const CPHShellSplitter& other) { return other.m_element >= element; });
        splitters.insert(after, CPHShellSplitter(CPHShellSplitter::splJoint, element, number));
    }
    const auto splitter = std::ranges::find_if(m_spliter_holder->m_splitters, [&](const CPHShellSplitter& other) {
        return other.m_type == CPHShellSplitter::splJoint && other.m_joint == number;
    });
    joint->JointDestroyInfo()->m_breaked = splitter->m_breaked = m_spliter_holder->m_has_breaks = true;
    return true;
}

bool CPHShell::CutOff(const u16 bone, const Fbox& form, const u16 number)
{
    const IBoneData& data = m_pKinematics->GetBoneData(bone);
    CPHElement* const of = cast_PHElement(get_PhysicsParrentElement(bone));
    if (!of || of->m_SelfID == bone || !all_rigid(data) || !form.is_valid())
        return false;

    CPhysicsShell* const cut = P_create_Shell();
    CPHShell& shell = *smart_cast<CPHShell*>(cut);
    shell.mXFORM.set(mXFORM);
    if (IsGroupObject())
        shell.RegisterToCLGroup(GetCLGroup());
    CPHElement* const element = shell.add_end(data, form);

    // What it is made of goes with it. A form larger than that is of the whole hand and not of its finger.
    BoneSet branch;
    const auto collect = [&](const auto& self, const IBoneData& one) -> void {
        branch.set(one.GetSelfID());
        for (u16 i = 0; i < one.GetNumChildren(); ++i)
            self(self, one.GetChild(i));
    };
    collect(collect, data);
    const float most = 2.f * element->getVolume();
    xr_vector<IPhysicsGeometry*> gone;
    for (u16 i = 0; i < of->numberOfGeoms(); ++i)
        if (CPHElementShape* const shape = of->Shape(i);
            shape->bone() < BoneSet::capacity && branch.test(shape->bone()) && shape->volume() < most)
            gone.push_back(shape);
    of->drop_geometry(gone);

    const Fmatrix from_body = Fmatrix().mul_43(
        Fmatrix().invert(m_pKinematics->LL_GetTransform(of->m_SelfID)), m_pKinematics->LL_GetTransform(bone));
    Fmatrix place = Fmatrix().mul_43(of->stands_at(), from_body);
    // An end has no form of its own on a body, and may be in the ground.
    Fvector middle, thick, down;
    form.get_CD(middle, thick);
    place.transform_tiny(middle);
    const Fvector from = of->mass_Center();
    const float way = down.sub(middle, from).magnitude();
    collide::rq_result ground;
    if (way > EPS_L && ph_world->ObjectSpace().RayPick(from, down.div(way), way, collide::rqtStatic, ground, nullptr))
        place.c.mad(down, ground.range - way - std::min({thick.x, thick.y, thick.z}));
    Fvector velocity, spin;
    of->GetPointVel(velocity, place.c);
    of->get_AngularVel(spin);

    // It takes its place from the skeleton it is still a part of.
    shell.set_Kinematics(m_pKinematics);
    shell.AfterSetActive();
    shell.set_Kinematics(nullptr);
    element->SetTransform(place);
    element->set_LinearVel(velocity);
    element->set_AngularVel(spin);
    m_cut_off.emplace_back(cut, number);
    return true;
}

void CPHShell::SplitProcess(PHSHELL_PAIR_VECTOR& out_shels)
{
    // Before the limbs they are on: those take along only what has not come off by itself.
    out_shels.insert(out_shels.end(), m_cut_off.begin(), m_cut_off.end());
    m_cut_off.clear();
    if (!m_spliter_holder)
        return;
    m_spliter_holder->SplitProcess(out_shels);
    if (!m_spliter_holder->m_splitters.size())
        xr_delete(m_spliter_holder);
}

u16 CPHShell::BoneIdToRootGeom(u16 id)
{
    if (!m_spliter_holder)
        return u16(-1);
    return m_spliter_holder->FindRootGeom(id);
}

void CPHShell::SetJointRootGeom(CPhysicsElement* root_e, CPhysicsJoint* J)
{
    R_ASSERT(root_e);
    R_ASSERT(J);
    CPHElement* e = cast_PHElement(root_e);
    CPHJoint* j = static_cast<CPHJoint*>(J);

    CPHFracturesHolder* f_holder = e->FracturesHolder();
    if (!f_holder)
        return;
    j->RootShape() = e->Shape(f_holder->LastFracture().m_start_geom_num);
}

void CPHShell::set_ApplyByGravity(bool flag)
{
    auto i = elements.begin();
    auto e = elements.end();
    for (; i != e; ++i)
        (*i)->set_ApplyByGravity(flag);
}

bool CPHShell::get_ApplyByGravity()
{
    if (elements.empty())
        return (false);

    VERIFY(elements.front());
    return (elements.front()->get_ApplyByGravity());
}

void CPHShell::applyGravityAccel(const Fvector& accel)
{
    if (!isActive())
        return;

    Fvector a;
    a.set(accel);
    a.mul((float)elements.size());
    auto i = elements.begin();
    auto e = elements.end();
    for (; i != e; ++i)
        (*i)->applyGravityAccel(a);
    EnableObject();
}

void CPHShell::setTorque(const Fvector& torque)
{
    auto i = elements.begin();
    auto e = elements.end();
    for (; i != e; ++i)
        (*i)->setTorque(torque);
}
void CPHShell::setForce(const Fvector& force)
{
    auto i = elements.begin();
    auto e = elements.end();
    for (; i != e; ++i)
        (*i)->setForce(force);
}
void CPHShell::add_Element(CPhysicsElement* E)
{
    CPHElement* ph_element = cast_PHElement(E);
    ph_element->SetShell(this);
    elements.push_back(ph_element);
}

void CPHShell::add_Joint(CPhysicsJoint* J)
{
    if (!J)
        return;
    joints.push_back(static_cast<CPHJoint*>(J));
    joints.back()->SetShell(this);
}

void CPHShell::add_BoneContactEvent(u16 bone_id, ContactEventFun* listener)
{
    const auto of_bone = std::ranges::find_if(
        elements, [bone_id](CPHElement* element) { return element->ShapeByBoneID(bone_id) != nullptr; });
    if (of_bone != elements.end())
        (*of_bone)->add_ContactEvent(listener);
}

float CPHShell::sunk() const
{
    float deepest = 0.f;
    for (const CPHElement* element : elements)
        if (element->body() != Solver::BodyId::none)
            deepest = std::max(deepest, ph_world->Bodies().sunk(element->body()));
    return deepest;
}

Fvector CPHShell::free_way(const Fvector& way) const
{
    xr_vector<Solver::BodyId> bodies;
    bodies.reserve(elements.size());
    for (const CPHElement* element : elements)
        if (element->body() != Solver::BodyId::none)
            bodies.push_back(element->body());
    return ph_world->Bodies().free_way(bodies, way);
}

template <typename Change>
void CPHShell::change_classes(Change change)
{
    change(m_classes);
    for (CPHElement* element : elements)
        element->classes_changed();
}

void CPHShell::RegisterToCLGroup(CGID g)
{
    change_classes([g](SPHCollideClasses& classes) { classes.join_group(g); });
}
bool CPHShell::IsGroupObject() { return m_classes.has(cbNCGroupObject); }
const CGID& CPHShell::GetCLGroup() const { return m_classes.group; }
void CPHShell::DisableCharacterCollision()
{
    change_classes([](SPHCollideClasses& classes) { classes.bits |= cbNCClassCharacter; });
}
void CPHShell::SetIgnoreStatic()
{
    change_classes([](SPHCollideClasses& classes) { classes.bits |= cbNCStatic; });
}
void CPHShell::SetIgnoreDynamic()
{
    change_classes([](SPHCollideClasses& classes) { classes.bits |= cbNCClassDynamic; });
}
void CPHShell::SetRagDoll()
{
    change_classes([](SPHCollideClasses& classes) { classes.bits |= cbClassRagDoll; });
}
void CPHShell::SetIgnoreRagDoll()
{
    change_classes([](SPHCollideClasses& classes) { classes.bits |= cbNCClassRagDoll; });
}
void CPHShell::SetIgnoreAnimated()
{
    change_classes([](SPHCollideClasses& classes) { classes.bits |= cbNCClassAnimated; });
}
void CPHShell::SetSmall()
{
    change_classes([](SPHCollideClasses& classes) { classes.bits |= cbClassSmall; });
}
void CPHShell::SetIgnoreSmall()
{
    change_classes([](SPHCollideClasses& classes) { classes.bits |= cbNCClassSmall; });
}
void CPHShell::CreateShellAnimator(CInifile const* ini, LPCSTR section)
{
    change_classes([](SPHCollideClasses& classes) { classes.bits |= cbClassAnimated; });
    m_pPhysicsShellAnimatorC = xr_new<CPhysicsShellAnimator>(this, ini, section);
    VERIFY(PhysicsRefObject());
    PhysicsRefObject()->ObjectProcessingActivate();
}

void CPHShell::get_Extensions(const Fvector& axis, float center_prg, float& lo_ext, float& hi_ext) const
{
    join_extensions(elements, axis, center_prg, lo_ext, hi_ext);
}

void CPHShell::ToAnimBonesPositions()
{
    VERIFY(PKinematics());

    auto i = elements.begin();
    auto e = elements.end();
    for (; i != e; ++i)
        (*i)->ToBonePos(PKinematics()->LL_GetBoneInstance((*i)->m_SelfID).mTransform);
}

bool CPHShell::AnimToVelocityState(float dt, float l_limit, float a_limit)
{
    auto i = elements.begin();
    auto e = elements.end();
    bool ret = true;
    for (; i != e; ++i)
        ret = (*i)->AnimToVel(dt, l_limit, a_limit) && ret;
    return ret;
}

void CPHShell::hold_pose(std::span<const Fmatrix> pose, std::span<const SPHMuscle> muscles)
{
    if (!isActive())
        return;
    // A joint comes after the one its first element hangs on: from the last one on, all that hangs on an element is
    // there before the element itself is added to what holds it.
    const ScratchScope scope;
    ScratchVector<Solver::Mass> masses(scope, elements.size());
    for (const CPHElement* const element : elements)
        masses.push_back(element->Mass().seen_from(element->stands_at()));
    const auto mass_of = [&](CPHElement* element) -> Solver::Mass& {
        return masses[std::ranges::find(elements, element) - elements.begin()];
    };
    for (CPHJoint* const joint : joints | std::views::reverse)
        mass_of(joint->PFirstElement()).add(mass_of(joint->PSecondElement()));

    for (CPHJoint* const joint : joints)
    {
        const u16 first = joint->PFirstElement()->m_SelfID, second = joint->PSecondElement()->m_SelfID;
        const SPHMuscle& muscle = muscles[second];
        const float strength = std::min(muscle.strength, 1.f);
        if (strength <= 0.f || muscle.frequency <= 0.f)
        {
            joint->let_go();
            continue;
        }
        const Solver::Mass& beyond = mass_of(joint->PSecondElement());
        Solver::Mass rest = masses[0];
        rest.take(beyond);
        const Fmatrix place = Fmatrix().mul_43(Fmatrix().invert(pose[first]), pose[second]);
        joint->hold(place, beyond, rest, muscle.frequency * strength, muscle.most * strength);
    }
}

void CPHShell::let_go()
{
    for (CPHJoint* const joint : joints)
        joint->let_go();
}

void CPHShell::start_moving(
    std::span<const Fmatrix> now, std::span<const Fmatrix> soon, const Fvector& way, float seconds)
{
    const Fmatrix& object = PhysicsRefObject()->ObjectXFORM();
    for (CPHElement* const element : elements)
    {
        const u16 bone = element->m_SelfID;
        element->start_moving(
            Fmatrix().mul_43(object, now[bone]), Fmatrix().mul_43(object, soon[bone]), way, seconds);
    }
}

void CPHShell::SetAnimated(bool v)
{
    auto i = elements.begin();
    auto e = elements.end();
    for (; i != e; ++i)
        (*i)->SetAnimated(v);
}

void CPHShell::AnimatorOnFrame()
{
    VERIFY(PPhysicsShellAnimator());
    PPhysicsShellAnimator()->OnFrame();
}
