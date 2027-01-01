#pragma once

#include "PHJoint.h"
#include "PHElement.h"
#include "PHDefs.h"
#include "PHShellSplitter.h"
#include "PHUpdateObject.h"

#include <memory>

class CPHShellSplitterHolder;
class CPhysicsShellAnimator;
class CPHVehicle;

// Bodies of the solver joined into one thing. The world updates it for as long as one of them moves.
class CPHShell : public CPhysicsShell, public CPHUpdateObject
{
    friend class CPHShellSplitterHolder;
    enum
    {
        flActive = 1 << 0,
        flActivating = 1 << 1,
        flRemoveCharacterCollisionAfterDisable = 1 << 2,
        flThrown = 1 << 3,
    };
    s16 m_active_count{};
    Flags8 m_flags{};
    ELEMENT_STORAGE elements;
    JOINT_STORAGE joints;
    CPHShellSplitterHolder* m_spliter_holder{};
    PHSHELL_PAIR_VECTOR m_cut_off; // since the last split
    SPHCollideClasses m_classes;

    CPhysicsShellAnimator* m_pPhysicsShellAnimatorC{};
    std::unique_ptr<CPHVehicle> m_vehicle;

public:
    Fmatrix m_object_in_root{Fidentity};
    CPHShell();
    ~CPHShell() override;
    void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id) override;
    void applyHit(const Fvector& pos, const Fvector& dir, float val, const u16 id, ALife::EHitType hit_type) override;

    void add_Element(CPhysicsElement* E) override;
    void ToAnimBonesPositions() override;
    bool AnimToVelocityState(float dt, float l_limit, float a_limit) override;
    // The world updates the shell from now on, and leaves it alone again.
    void EnableObject();
    void DisableObject();
    void SetAirResistance(float linear = g_free_bodies->air, float angular = g_free_bodies->turn_air) override
    {
        for (auto& it : elements)
            it->SetAirResistance(linear, angular);
    }
    void GetAirResistance(float& linear, float& angular) override
    {
        elements.front()->GetAirResistance(linear, angular);
    }
    void add_Joint(CPhysicsJoint* J) override;

    void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val) override;

    void Update() override;

    void Activate(const Fmatrix& m0, float dt01, const Fmatrix& m2, bool disable = false) override;
    void Activate(
        const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable = false) override;
    void Activate(bool disable = false, bool not_set_bone_callbacks = false) override;
    void Activate(const Fmatrix&, bool = false) override {}

    CPhysicsShellAnimator* PPhysicsShellAnimator() override { return m_pPhysicsShellAnimatorC; };
    CPHVehicle& go_on_wheels(const Fmatrix& object, std::span<const SPHWheelDesc> wheels) override;
    CPHVehicle* vehicle() const override { return m_vehicle.get(); }
    void Build(bool disable = false) override;
    void RunSimulation(bool place_current_forms = true) override;
    void net_Export(NET_Packet& P) override;
    void AfterSetActive();
    void PureActivate();
    void Deactivate() override;
    const CGID& GetCLGroup() const override;
    void RegisterToCLGroup(CGID g) override;
    bool IsGroupObject() override;
    void SetIgnoreStatic() override;
    void SetIgnoreDynamic() override;
    void SetRagDoll() override;
    void SetIgnoreRagDoll() override;

    void CreateShellAnimator(CInifile const* ini, LPCSTR section) override;
    void SetIgnoreAnimated() override;

    void SetSmall() override;
    void SetIgnoreSmall() override;

    const SPHCollideClasses& collide_classes() const override { return m_classes; }
    void setMass(float M) override;

    void setMass1(float M) override;
    float getMass() override;
    void setDensity(float M) override;
    float getDensity() override;
    float getVolume() override;
    void get_Extensions(const Fvector& axis, float center_prg, float& lo_ext, float& hi_ext) const override;
    void applyForce(const Fvector& dir, float val) override;
    void applyForce(float x, float y, float z) override;
    void applyImpulse(const Fvector& dir, float val) override;
    void applyGravityAccel(const Fvector& accel) override;
    void setTorque(const Fvector& torque) override;
    void setForce(const Fvector& force) override;
    void set_JointResistance(float force) override
    {
        for (auto& it : joints)
        {
            it->SetForce(force);
            it->SetVelocity();
            //it->SetForceAndVelocity(force);
        }
    }
    void hold_pose(std::span<const Fmatrix> pose, std::span<const SPHMuscle> muscles) override;
    void let_go() override;
    void start_moving(
        std::span<const Fmatrix> now, std::span<const Fmatrix> next, const Fvector& way, float seconds) override;
    void set_DynamicLimits(
        float l_limit = g_free_bodies->fastest, float w_limit = g_free_bodies->fastest_turn) override;
    void set_DynamicScales(float l_scale = g_free_bodies->slowed, float w_scale = g_free_bodies->turn_slowed) override;
    void set_ContactCallback(ContactCallbackFun* callback) override;
    void SetAnimated(bool v) override;
    void add_ContactEvent(ContactEventFun* listener) override;
    void remove_ContactEvent(ContactEventFun* listener) override;
    void forget_contact_rules();
    void set_PhysicsRefObject(IPhysicsShellHolder* ref_object) override;
    IPhysicsShellHolder* PhysicsRefObject() { return (*elements.begin())->PhysicsRefObject(); }
    // breakbable interface
    bool isBreakable() override;
    bool isFractured() override;
    bool BreakJoint(u16 bone) override;
    bool CutOff(u16 bone, const Fbox& form, u16 number) override;
    void SplitProcess(PHSHELL_PAIR_VECTOR& out_shels) override;
    void BlockBreaking() override
    {
        if (m_spliter_holder)
            m_spliter_holder->SetUnbreakable();
    }
    void UnblockBreaking() override
    {
        if (m_spliter_holder)
            m_spliter_holder->SetBreakable();
    }
    bool IsBreakingBlocked() override { return m_spliter_holder && m_spliter_holder->IsUnbreakable(); }
    ///////	////////////////////////////////////////////////////////////////////////////////////////////
    void get_LinearVel(Fvector& velocity) const override;
    void get_AngularVel(Fvector& velocity) const override;
    void set_LinearVel(const Fvector& velocity) override;
    void set_AngularVel(const Fvector& velocity) override;
    void TransformPosition(const Fmatrix& form) override;
    void SetGlTransformDynamic(const Fmatrix& form) override;
    void set_ApplyByGravity(bool flag, const void* by) override;
    bool get_ApplyByGravity() override;
    void SetMaterial(u16 m) override;
    void SetMaterial(LPCSTR m) override;
    ELEMENT_STORAGE& Elements() { return elements; }
    const JOINT_STORAGE& Joints() const { return joints; }
    CPhysicsElement* get_Element(u16 bone_id) override;
    CPhysicsElement* get_Element(const shared_str& bone_name) override;
    CPhysicsElement* get_Element(LPCSTR bone_name) override;
    const CPhysicsElement* get_ElementByStoreOrder(u16 num) const override;
    CPhysicsElement* get_ElementByStoreOrder(u16 num) override;
    CPhysicsElement* get_PhysicsParrentElement(u16 bone_id) override;
    u16 get_ElementsNumber() const override { return (u16)elements.size(); }
    CPHSynchronize* get_ElementSync(u16 element) override;
    CPhysicsElement* NearestToPoint(const Fvector& point, NearestToPointCallback* cb = nullptr) override;
    CPhysicsJoint* get_Joint(u16 bone_id) override;
    CPhysicsJoint* get_Joint(const shared_str& bone_name) override;
    CPhysicsJoint* get_Joint(LPCSTR bone_name) override;
    CPhysicsJoint* get_JointByStoreOrder(u16 num) override;
    u16 get_JointsNumber() override;
    void add_BoneContactEvent(u16 bone_id, ContactEventFun* listener) override;

    void Enable() override;
    void Disable() override;
    void DisableCollision() override;
    void EnableCollision() override;
    void DisableCharacterCollision() override;
    void SetRemoveCharacterCollLADisable() override { m_flags.set(flRemoveCharacterCollisionAfterDisable, TRUE); }
    bool isEnabled() const override { return CPHUpdateObject::IsActive(); }
    bool isActive() const override { return !!m_flags.test(flActive); }
    bool isFullActive() const override { return isActive() && !m_flags.test(flActivating); }
    void SetNotActivating() { m_flags.set(flActivating, FALSE); }
    IC void SetObjVsShellTransform(const Fmatrix& root_transform);
    // CPHUpdateObject
    void PhDataUpdate(float step) override;
    void PhTune(float step) override;
    float sunk() const override;
    Fvector free_way(const Fvector& way) const override;
    void build_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map = nullptr) override;
    void preBuild_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map) override;
    void ActivatingBonePoses(IKinematics& K) override;
    void ZeroCallbacks() override;
    void ResetCallbacks(u16 id) override;
    void SetCallbacks() override;
    void EnabledCallbacks(BOOL val) override;
    void set_DisableParams(const SAllDDOParams& params) override;
    void UpdateRoot() override;
    void SmoothElementsInertia(float k) override;
    void InterpolateGlobalTransform(Fmatrix* m) override;
    void InterpolateGlobalPosition(Fvector* v) override;
    void AnimatorOnFrame() override;
    void GetGlobalTransformDynamic(Fmatrix* m) override;
    void GetGlobalPositionDynamic(Fvector* v) override;
    Fmatrix& ObjectInRoot() override { return m_object_in_root; }
    void ObjectToRootForm(const Fmatrix& form) override;
    void SetTransform(const Fmatrix& m0) override;

    void SetThrown() override;
    ///////////	//////////////////////////////////////////////////////////////////////////////////////////
    void PassEndElements(u16 from, u16 to, CPHShell* dest);
    void PassEndJoints(u16 from, u16 to, CPHShell* dest);
    void DeleteJoint(u16 joint);
    // The vehicle goes on without what leaves the shell, and no further without its chassis.
    void leaves_vehicle(u16 from, u16 to);
    u16 BoneIdToRootGeom(u16 id);
    /////////////////////////////////////////////////////////////////////////////////////////////////////
private:
    void place_elements(bool disable);
    void start_joints();
    void start_updates();
    void stop_updates();
    // The holder is worked on in every frame while the shell is updated; it learns of that when it is drawn next.
    void vis_update_activate();
    void vis_update_deactivate();
    void meet_doors();
    template <typename Change>
    void change_classes(Change change);
    // breakable
    void setElementSplitter(u16 element_number, u16 splitter_position);
    void setEndJointSplitter();
    void AddSplitter(CPHShellSplitter::EType type, u16 element, u16 joint);
    void AddSplitter(CPHShellSplitter::EType type, u16 element, u16 joint, u16 position);
    /////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    void AddElementRecursive(
        CPhysicsElement* root_e, u16 id, Fmatrix global_parent, u16 element_number, bool* vis_check);
    void ZeroCallbacksRecursive(u16 id);
    void ResetCallbacksRecursive(u16 id, u16 element);
    CPHElement* add_end(const IBoneData& bone, const Fbox& form);
    void SetJointRootGeom(CPhysicsElement* root_e, CPhysicsJoint* J);
    void ExplosionHit(const Fvector& pos, const Fvector& dir, float val, const u16 id);
    void ClearBreakInfo();
    IC CPHElement& root_element()
    {
        VERIFY(!elements.empty());
        return *(*elements.begin());
    }

public:
};

IC void CPHShell::SetObjVsShellTransform(const Fmatrix& root_transform)
{
    m_object_in_root.set(root_transform);
    m_object_in_root.invert();
    SetNotActivating();
}
