#pragma once

#include "PHJoint.h"
#include "PHElement.h"
#include "PHDefs.h"
#include "PHShellSplitter.h"
#include "PHMoveStorage.h"

class CPHShellSplitterHolder;
class CPhysicsShellAnimator;

class CPHShell : public CPhysicsShell, public CPHObject
{
    friend class CPHShellSplitterHolder;
    enum
    {
        flActive = 1 << 0,
        flActivating = 1 << 1,
        flRemoveCharacterCollisionAfterDisable = 1 << 2,
    };
    s16 m_active_count;
    Flags8 m_flags;
    ELEMENT_STORAGE elements;
    JOINT_STORAGE joints;
    CPHShellSplitterHolder* m_spliter_holder;
    CPHMoveStorage m_traced_geoms;

    CPhysicsShellAnimator* m_pPhysicsShellAnimatorC;

private:
#ifdef DEBUG
    IPhysicsShellHolder* ref_object() override { return PhysicsRefObject(); }
#endif

protected:
    dSpaceID m_space;

public:
    Fmatrix m_object_in_root;
    CPHShell();
    ~CPHShell() override;
    void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id) override;
    void applyHit(const Fvector& pos, const Fvector& dir, float val, const u16 id, ALife::EHitType hit_type) override;

    static void BonesCallback(CBoneInstance* B);
    static void StataticRootBonesCallBack(CBoneInstance* B);
    BoneCallbackFun* GetBonesCallback() override { return BonesCallback; }
    BoneCallbackFun* GetStaticObjectBonesCallback() override
    {
        VERIFY(false);
        return StataticRootBonesCallBack;
    }
    void add_Element(CPhysicsElement* E) override;
    void ToAnimBonesPositions(motion_history_state history_state) override;
    bool AnimToVelocityState(float dt, float l_limit, float a_limit) override;
    void SetBonesCallbacksOverwrite(bool v) override;
    void SetPhObjectInElements();
    void EnableObject(CPHObject* obj) override;
    virtual void DisableObject();
    void SetAirResistance(dReal linear = default_k_l, dReal angular = default_k_w) override
    {
        for (auto& it : elements)
            it->SetAirResistance(linear, angular);
    }
    void GetAirResistance(float& linear, float& angular) override
    {
        elements.front()->GetAirResistance(linear, angular);
    }
    void add_Joint(CPhysicsJoint* J) override;

    CPHIsland* PIsland() override { return &Island(); };
    void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val) override;

    void Update() override;

    void Activate(const Fmatrix& m0, float dt01, const Fmatrix& m2, bool disable = false) override;
    void Activate(
        const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable = false) override;
    void Activate(bool disable = false, bool not_set_bone_callbacks = false) override;
    void Activate(const Fmatrix& start_from, bool disable = false) override{};

    CPhysicsShellAnimator* PPhysicsShellAnimator() override { return m_pPhysicsShellAnimatorC; };
private:
    void activate(bool disable);

public:
    void Build(bool disable = false) override;
    void RunSimulation(bool place_current_forms = true) override;
    void net_Import(NET_Packet& P) override;
    void net_Export(NET_Packet& P) override;
    void PresetActive();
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

    const CLBits& collide_bits() const override { return CPHObject::collide_bits(); };
    const _flags<CLClassBits>& collide_class_bits() const override { return CPHObject::collide_class_bits(); }
    void setMass(float M) override;

    void setMass1(float M) override;
    void setEquelInertiaForEls(const dMass& M) override;
    void addEquelInertiaToEls(const dMass& M) override;
    void MassAddBox(float mass, const Fvector& full_size) override;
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
    void set_DynamicLimits(float l_limit = default_l_limit, float w_limit = default_w_limit) override;
    void set_DynamicScales(float l_scale = default_l_scale, float w_scale = default_w_scale) override;
    void set_ContactCallback(ContactCallbackFun* callback) override;
    void set_ObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void SetAnimated(bool v) override;
    void add_ObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void remove_ObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void set_CallbackData(void* cd) override;
    void* get_CallbackData() override;
    void set_PhysicsRefObject(IPhysicsShellHolder* ref_object) override;
    IPhysicsShellHolder* PhysicsRefObject() { return (*elements.begin())->PhysicsRefObject(); }
    // breakbable interface
    bool isBreakable() override;
    bool isFractured() override;
    CPHShellSplitterHolder* SplitterHolder() override { return m_spliter_holder; }
    void SplitterHolderActivate() override;
    void SplitterHolderDeactivate() override;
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
    void TransformPosition(const Fmatrix& form, motion_history_state history_state) override;
    void SetGlTransformDynamic(const Fmatrix& form) override;
    void set_ApplyByGravity(bool flag) override;
    bool get_ApplyByGravity() override;
    void SetMaterial(u16 m) override;
    void SetMaterial(LPCSTR m) override;
    ELEMENT_STORAGE& Elements() override { return elements; }
    CPhysicsElement* get_Element(u16 bone_id) override;
    CPhysicsElement* get_Element(const shared_str& bone_name) override;
    CPhysicsElement* get_Element(LPCSTR bone_name) override;
    const CPhysicsElement* get_ElementByStoreOrder(u16 num) const override;
    CPhysicsElement* get_ElementByStoreOrder(u16 num) override;
    CPhysicsElement* get_PhysicsParrentElement(u16 bone_id) override;
    u16 get_ElementsNumber() const override { return (u16)elements.size(); }
    CPHSynchronize* get_ElementSync(u16 element) override;
    u16 get_elements_number() override { return get_ElementsNumber(); }
    CPHSynchronize* get_element_sync(u16 element) override { return get_ElementSync(element); }
    CPhysicsElement* NearestToPoint(const Fvector& point, NearestToPointCallback* cb = nullptr) override;
    CPhysicsJoint* get_Joint(u16 bone_id) override;
    CPhysicsJoint* get_Joint(const shared_str& bone_name) override;
    CPhysicsJoint* get_Joint(LPCSTR bone_name) override;
    CPhysicsJoint* get_JointByStoreOrder(u16 num) override;
    u16 get_JointsNumber() override;
    CODEGeom* get_GeomByID(u16 bone_id) override;

    void Enable() override;
    void Disable() override;
    void DisableCollision() override;
    void EnableCollision() override;
    void DisableCharacterCollision() override;
    void SetRemoveCharacterCollLADisable() override { m_flags.set(flRemoveCharacterCollisionAfterDisable, TRUE); }
    bool isEnabled() const override { return CPHObject::is_active(); }
    bool isActive() const override { return !!m_flags.test(flActive); }
    bool isFullActive() const override { return isActive() && !m_flags.test(flActivating); }
    void SetNotActivating() { m_flags.set(flActivating, FALSE); }
    IC void SetObjVsShellTransform(const Fmatrix& root_transform);
    // CPHObject
    void vis_update_activate() override;
    void vis_update_deactivate() override;
    void PureStep(float step) override;
    void CollideAll() override;
    void PhDataUpdate(dReal step) override;
    void PhTune(dReal step) override;
    void InitContact(dContact* c, bool& do_collide, u16 /*material_idx_1*/, u16 /*material_idx_2*/) override{};
    void FreezeContent() override;
    void UnFreezeContent() override;
    void Freeze() override;
    void UnFreeze() override;
    void NetInterpolationModeON() override { CPHObject::NetInterpolationON(); }
    void NetInterpolationModeOFF() override { CPHObject::NetInterpolationOFF(); }
    virtual void StepFrameUpdate(dReal step){};
    CPHMoveStorage* MoveStorage() override { return &m_traced_geoms; }
    void build_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map = nullptr) override;
    void preBuild_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map) override;
    void ActivatingBonePoses(IKinematics& K) override;
    void ZeroCallbacks() override;
    void ResetCallbacks(u16 id, Flags64& mask) override;
    void PlaceBindToElForms();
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
    virtual dSpaceID dSpace() { return m_space; }
    void SetTransform(const Fmatrix& m0, motion_history_state history_state) override;

    void AddTracedGeom(u16 element = 0, u16 geom = 0) override;
    void SetAllGeomTraced() override;

    void ClearTracedGeoms() override;
    void DisableGeomTrace() override;
    void EnableGeomTrace() override;
    bool HasTracedGeoms() override { return !m_traced_geoms.empty(); }
    void SetPrefereExactIntegration() override;
    void CutVelocity(float l_limit, float a_limit) override;
    ///////////	//////////////////////////////////////////////////////////////////////////////////////////
    void CreateSpace();
    void PassEndElements(u16 from, u16 to, CPHShell* dest);
    void PassEndJoints(u16 from, u16 to, CPHShell* dest);
    void DeleteElement(u16 element);
    void DeleteJoint(u16 joint);
    u16 BoneIdToRootGeom(u16 id);
    /////////////////////////////////////////////////////////////////////////////////////////////////////
protected:
    void get_spatial_params() override;
    dGeomID dSpacedGeom() override { return (dGeomID)m_space; }
    void ClearRecentlyDeactivated() override;
    void ClearCashedTries();

private:
    // breakable
    void setEndElementSplitter();
    void setElementSplitter(u16 element_number, u16 splitter_position);
    void setEndJointSplitter();
    void AddSplitter(CPHShellSplitter::EType type, u16 element, u16 joint);
    void AddSplitter(CPHShellSplitter::EType type, u16 element, u16 joint, u16 position);
    /////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    void AddElementRecursive(
        CPhysicsElement* root_e, u16 id, Fmatrix global_parent, u16 element_number, bool* vis_check);
    void PlaceBindToElFormsRecursive(Fmatrix parent, u16 id, u16 element, Flags64& mask);
    void BonesBindCalculate(u16 id_from = 0);
    void BonesBindCalculateRecursive(Fmatrix parent, u16 id);
    void ZeroCallbacksRecursive(u16 id);
    void SetCallbacksRecursive(u16 id, u16 element);
    void ResetCallbacksRecursive(u16 id, u16 element, Flags64& mask);
    void SetJointRootGeom(CPhysicsElement* root_e, CPhysicsJoint* J);
    void ReanableObject();
    void ExplosionHit(const Fvector& pos, const Fvector& dir, float val, const u16 id);
    void ClearBreakInfo();
    Fmatrix& get_animation_root_matrix(Fmatrix& m);
    void update_root_transforms();
    IC CPHElement& root_element()
    {
        VERIFY(!elements.empty());
        return *(*elements.begin());
    }

public:
#ifdef DEBUG
    void dbg_draw_velocity(float scale, u32 color) override;
    void dbg_draw_force(float scale, u32 color) override;
    void dbg_draw_geometry(float scale, u32 color, Flags32 flags = Flags32().assign(0)) const override;
#endif
};

IC void CPHShell::SetObjVsShellTransform(const Fmatrix& root_transform)
{
    m_object_in_root.set(root_transform);
    m_object_in_root.invert();
    SetNotActivating();
}
