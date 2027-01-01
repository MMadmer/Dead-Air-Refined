#pragma once

#include "xrCore/_flags.h"
#include "xrCore/Animation/Bone.hpp"
#include "IPhysicsShell.h"

#include "PHDefs.h"
#include "PhysicsCommon.h"
#include "ContactRules.h"
#include "CollideClasses.h"
#include "Common/world/HitType.h"

#include "xrScriptEngine/ScriptExporter.hpp"

#include <span>

// fwd. decl.
class CPhysicsJoint;
class CPhysicsElement;
class CPhysicsShell;
class CPHFracture;
class CPHJointDestroyInfo;
class CPHSynchronize;
class IPhysicsShellHolder;
class CGameObject;
class NET_Packet;
struct SBoneShape;
struct NearestToPointCallback;
class IKinematics;
class shared_str;
struct SAllDDOParams;
struct Fsphere;
struct Fobb;
struct Fquaternion;

struct physicsBone
{
    CPhysicsJoint* joint;
    CPhysicsElement* element;
    physicsBone()
    {
        joint = nullptr;
        element = nullptr;
    }
};
using BONE_P_MAP = xr_map<u16, physicsBone>;
using BONE_P_PAIR_CIT = const BONE_P_MAP::iterator;
// ABSTRACT:
class CPhysicsBase;
extern void get_box(const CPhysicsBase* shell, const Fmatrix& form, Fvector& sz, Fvector& c);

class CPhysicsBase
{
public:
    Fmatrix mXFORM; // In parent space
public:
    virtual void Activate(const Fmatrix& m0, float dt01, const Fmatrix& m2, bool disable = false) = 0;
    virtual void Activate(
        const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable = false) = 0;
    virtual void Activate(bool disable = false, bool not_set_bone_callbacks = false) = 0;
    virtual void Activate(const Fmatrix& form, bool disable = false) = 0;
    virtual const Fmatrix& XFORM() const { return mXFORM; }
    virtual void get_xform(Fmatrix& form) const { form.set(XFORM()); }
    virtual void InterpolateGlobalTransform(Fmatrix* m) = 0;
    virtual void InterpolateGlobalPosition(Fvector* v) = 0;

    virtual void net_Export(NET_Packet& P) = 0;
    virtual void GetGlobalPositionDynamic(Fvector* v) = 0;
    virtual bool isBreakable() = 0;
    virtual bool isEnabled() const = 0;
    virtual bool isActive() const = 0;
    virtual bool isFullActive() const = 0;
    virtual void Deactivate() = 0;
    virtual void Enable() = 0;
    /////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void setMass(float M) = 0;
    virtual void setDensity(float M) = 0;
    virtual float getMass() = 0;
    virtual float getDensity() = 0;
    virtual float getVolume() = 0;
    virtual void get_Extensions(const Fvector& axis, float center_prg, float& lo_ext, float& hi_ext) const = 0;
    virtual void get_Box(Fvector& sz, Fvector& c) const { get_box(this, mXFORM, sz, c); }
    /////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void applyForce(const Fvector& dir, float val) = 0;
    virtual void applyForce(float x, float y, float z) = 0;
    virtual void applyImpulse(const Fvector& dir, float val) = 0;
    virtual void setTorque(const Fvector& torque) = 0;
    virtual void setForce(const Fvector& force) = 0;
    virtual void applyGravityAccel(const Fvector& accel) = 0;
    virtual void SetAirResistance(float linear = g_free_bodies->air, float angular = g_free_bodies->turn_air) = 0;
    virtual void GetAirResistance(float& linear, float& angular) = 0;
    virtual void set_DynamicLimits(
        float l_limit = g_free_bodies->fastest, float w_limit = g_free_bodies->fastest_turn) = 0;
    virtual void set_DynamicScales(
        float l_scale = g_free_bodies->slowed, float w_scale = g_free_bodies->turn_slowed) = 0;
    virtual void set_ContactCallback(ContactCallbackFun* callback) = 0;
    // Hears of what the bodies meet, once a step is over.
    virtual void add_ContactEvent(ContactEventFun* listener) = 0;
    virtual void remove_ContactEvent(ContactEventFun* listener) = 0;
    virtual void SetAnimated(bool v) = 0;
    virtual void set_PhysicsRefObject(IPhysicsShellHolder* ref_object) = 0;
    virtual void set_LinearVel(const Fvector& velocity) = 0;
    virtual void set_AngularVel(const Fvector& velocity) = 0;
    virtual void TransformPosition(const Fmatrix& form) = 0;
    // `by` is who takes the weight of the body or gives it back (Bearers.h). It falls once nobody has it.
    virtual void set_ApplyByGravity(bool flag, const void* by) = 0;
    virtual bool get_ApplyByGravity() = 0;

    virtual void SetMaterial(u16 m) = 0;
    virtual void SetMaterial(LPCSTR m) = 0;
    virtual void set_DisableParams(const SAllDDOParams& params) = 0;
    virtual void SetTransform(const Fmatrix& m0) = 0;
    virtual ~CPhysicsBase(){};
};

// ABSTRACT:
// Element is fully Rigid and consists of one or more forms, such as sphere, box, cylinder, etc.
class CPhysicsElement : public CPhysicsBase, public IPhysicsElement, public IBoneBody
{
public:
    u16 m_SelfID;
    virtual CPhysicsShell* PhysicsShell() = 0;
    void set_ContactCallback(ContactCallbackFun* callback) override = 0;
    virtual IPhysicsShellHolder* PhysicsRefObject() = 0;
    virtual void add_Sphere(const Fsphere& V) = 0;
    virtual void add_Box(const Fobb& V) = 0;
    virtual void add_Shape(const SBoneShape& shape) = 0;
    virtual void add_Shape(const SBoneShape& shape, const Fmatrix& offset) = 0;
    const IPhysicsGeometry* geometry(u16 i) const override = 0;
    // Moves the shapes of an element that is not simulated to this one, each one where it stands; `taken` names them.
    virtual void take_geometry(CPhysicsElement& from, xr_vector<IPhysicsGeometry*>& taken) = 0;
    // Destroys the shapes that were taken.
    virtual void drop_geometry(xr_vector<IPhysicsGeometry*>& taken) = 0;
    virtual bool has_geoms() = 0;
    virtual void add_Mass(const SBoneShape& shape, const Fmatrix& offset, const Fvector& mass_center, float mass,
        CPHFracture* fracture = nullptr) = 0;
    virtual void set_ParentElement(CPhysicsElement* p) = 0;
    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void set_BoxMass(const Fobb& box, float mass) = 0;
    virtual void setMassMC(float M, const Fvector& mass_center) = 0;
    virtual void applyImpulseVsMC(const Fvector& pos, const Fvector& dir, float val) = 0;
    virtual void applyImpulseVsGF(const Fvector& pos, const Fvector& dir, float val) = 0;
    virtual void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id) = 0;
    /////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void setDensityMC(float M, const Fvector& mass_center) = 0;
    virtual void setQuaternion(const Fquaternion& quaternion) = 0;
    virtual u16 setGeomFracturable(CPHFracture& fracture) = 0;
    virtual CPHFracture& Fracture(u16 num) = 0;
    /////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    u16 numberOfGeoms() const override = 0;
    Fvector mass_Center() const override = 0;
    virtual const Fvector& local_mass_Center() = 0;
    virtual float getRadius() = 0;
    virtual void GetGlobalTransformDynamic(Fmatrix* m) const = 0;
    virtual const SPHContactRules& contact_rules() const = 0;
    virtual void set_contact_rules(const SPHContactRules& rules) = 0;
    virtual void Fix() = 0;
    virtual void ReleaseFixed() = 0;
    virtual bool isFixed() = 0;
    ////////////////////////////////////////////////////////////////IPhysicsElement////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    const Fmatrix& XFORM() const override { return CPhysicsBase::XFORM(); }
    // virtual		void						CalculateBoneTransform					( Fmatrix &bone_transform )const
    // =
    // 0;
    virtual void GetPointVel(Fvector& res_vel, const Fvector& point) const = 0;
    //	virtual			void						get_LinearVel							( Fvector& velocity )
    //const
    //{ get_LinearVel( velocity ); }
    //	virtual			void						get_AngularVel							( Fvector& velocity )
    //const
    //{ get_AngularVel( velocity ); }
    void get_Box(Fvector& sz, Fvector& c) const override { return CPhysicsBase::get_Box(sz, c); }
    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    ~CPhysicsElement() override{};

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// ABSTRACT:
// Joint between two elements

class CPhysicsJoint
{
public:
    bool bActive;
    enum eVs
    { // coordinate system
        vs_first, // in first local
        vs_second, // in second local
        vs_global // in global
    };
    enum enumType
    { // joint type
        ball, // ball-socket
        hinge, // standart hinge 1 - axis
        hinge2, // for car wheels 2-axes
        full_control, // 3 - axes control (eiler - angles)
        slider
    };
    //////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    enumType eType; // type of the joint
public:
    virtual ~CPhysicsJoint(){};
    virtual u16 BoneID() = 0;
    virtual void SetBoneID(u16 bone_id) = 0;
    virtual CPhysicsElement* PFirst_element() = 0;
    virtual CPhysicsElement* PSecond_element() = 0;
    virtual u16 GetAxesNumber() = 0;
    virtual void Activate() = 0;
    virtual void Create() = 0;
    virtual void RunSimulation() = 0;
    virtual void Deactivate() = 0;
    virtual void SetBackRef(CPhysicsJoint** j) = 0;
    virtual void SetAnchor(const Fvector& position) = 0;
    virtual void SetAxisSDfactors(float spring_factor, float damping_factor, int axis_num) = 0;
    virtual void SetJointSDfactors(float spring_factor, float damping_factor) = 0;
    virtual void SetAnchorVsFirstElement(const Fvector& position) = 0;
    virtual void SetAnchorVsSecondElement(const Fvector& position) = 0;
    //////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void SetAxisDir(const Fvector& orientation, const int axis_num) = 0;
    virtual void SetAxisDirVsFirstElement(const Fvector& orientation, const int axis_num) = 0;
    virtual void SetAxisDirVsSecondElement(const Fvector& orientation, const int axis_num) = 0;

    //////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void SetAnchor(const float x, const float y, const float z) = 0;
    virtual void SetAnchorVsFirstElement(const float x, const float y, const float z) = 0;
    virtual void SetAnchorVsSecondElement(const float x, const float y, const float z) = 0;
    //////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void SetAxisDir(const float x, const float y, const float z, const int axis_num) = 0;
    virtual void SetAxisDirVsFirstElement(const float x, const float y, const float z, const int axis_num) = 0;
    virtual void SetAxisDirVsSecondElement(const float x, const float y, const float z, const int axis_num) = 0;

    //////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void SetLimits(const float low, const float high, const int axis_num) = 0;
    //////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void SetBreakable(float force) = 0;
    virtual CPHJointDestroyInfo* JointDestroyInfo() = 0;
    virtual bool isBreakable() = 0;
    virtual void SetForceAndVelocity(const float force, const float velocity = 0.f, const int axis_num = -1) = 0;
    virtual void GetMaxForceAndVelocity(float& force, float& velocity, int axis_num) = 0;
    virtual float GetAxisAngle(int axis_num) = 0;
    virtual float GetAxisAngleRate(int axis_num) = 0;
    virtual void GetAxisSDfactors(float& spring_factor, float& damping_factor, int axis_num) = 0;
    virtual void GetJointSDfactors(float& spring_factor, float& damping_factor) = 0;
    virtual void GetLimits(float& lo_limit, float& hi_limit, int axis_num) = 0;
    virtual void GetAxisDirDynamic(int num, Fvector& axis) = 0;
    virtual void GetAnchorDynamic(Fvector& anchor) = 0;
    virtual bool IsWheelJoint() = 0;
    virtual bool IsHingeJoint() = 0;
    virtual void SetForce(const float force, const int axis_num = -1) = 0;
    virtual void SetVelocity(const float velocity = 0.f, const int axis_num = -1) = 0;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// ABSTRACT:
class CPhysicsShellAnimator;
class CPHVehicle;
struct SPHWheelDesc;

// How a joint of a body is held in a pose.
struct SPHMuscle
{
    float frequency{}; // Hz it would swing with, all that hangs on it included
    float most{}; // N m
    float strength{}; // 0 to 1: how much there is of both; none: the joint hangs as if it had no muscle
};

class CPhysicsShell : public CPhysicsBase, public IPhysicsShell
{
protected:
    IKinematics* m_pKinematics;

public:
public:
    IC IKinematics* PKinematics() { return m_pKinematics; }
    ////////////////////////////////////////////////////IPhysicsShell///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    const Fmatrix& XFORM() const override { return CPhysicsBase::XFORM(); }
    const IPhysicsElement& Element(u16 index) const override { return *get_ElementByStoreOrder(index); };
    virtual void GetGlobalTransformDynamic(Fmatrix* m) = 0;
    // virtual			u16							get_ElementsNumber							( )																const
    // =
    // 0;

    ///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual CPhysicsShellAnimator* PPhysicsShellAnimator() = 0;
    // The active shell of an object that stands at `object` becomes a vehicle (PHVehicle.h), until it is deactivated.
    virtual CPHVehicle& go_on_wheels(const Fmatrix& object, std::span<const SPHWheelDesc> wheels) = 0;
    virtual CPHVehicle* vehicle() const = 0;
    void set_Kinematics(IKinematics* p) { m_pKinematics = p; }
    virtual void set_JointResistance(float force) = 0;
    // The joints pull the bodies into a pose of the model, each by the muscle of its bone, from now until they are let
    // go; both lists have an item for every bone. A resistance set meanwhile is felt after that.
    virtual void hold_pose(std::span<const Fmatrix> pose, std::span<const SPHMuscle> muscles) = 0;
    virtual void let_go() = 0;
    // Every body moves as its bone does between two poses of the model `seconds` apart, `way` metres a second beside that.
    virtual void start_moving(
        std::span<const Fmatrix> now, std::span<const Fmatrix> next, const Fvector& way, float seconds) = 0;
    virtual void add_Element(CPhysicsElement* E) = 0;
    virtual void add_Joint(CPhysicsJoint* E) = 0;
    ////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    //////////////
    virtual const CGID& GetCLGroup() const = 0;
    virtual void RegisterToCLGroup(CGID g) = 0;
    virtual bool IsGroupObject() = 0;
    virtual void SetIgnoreStatic() = 0;
    virtual void SetIgnoreDynamic() = 0;
    virtual void SetRagDoll() = 0;
    virtual void SetIgnoreRagDoll() = 0;
    virtual const SPHCollideClasses& collide_classes() const = 0;
    virtual void CreateShellAnimator(CInifile const* ini, LPCSTR section) = 0;
    virtual void SetIgnoreAnimated() = 0;
    //	virtual			bool						Animated									()
    //=
    // 0;
    virtual void AnimatorOnFrame() = 0;
    virtual void SetSmall() = 0;
    virtual void SetIgnoreSmall() = 0;
    virtual bool isFractured() = 0;
    // The joint of that bone gives way now, whatever it bears, and what hangs on it goes with the next split. False for a
    // bone without a joint of its own.
    virtual bool BreakJoint(u16 bone) = 0;
    // A part of the body of another bone, a hand of a forearm, gets a body of its own in that form, given in the space of
    // its bone, and is handed out by the next split under that number. Nothing below it may have a joint.
    virtual bool CutOff(u16 bone, const Fbox& form, u16 number) = 0;
    virtual void SplitProcess(PHSHELL_PAIR_VECTOR& out_shels) = 0;
    virtual void BlockBreaking() = 0;
    virtual void UnblockBreaking() = 0;
    virtual bool IsBreakingBlocked() = 0;
    virtual void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val) = 0;
    virtual void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id) = 0;
    virtual void applyHit(
        const Fvector& pos, const Fvector& dir, float val, const u16 id, ALife::EHitType hit_type) = 0;
    virtual void Update() = 0;
    /////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void get_LinearVel(Fvector& velocity) const = 0;
    virtual void get_AngularVel(Fvector& velocity) const = 0;
    ///////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
    virtual void setMass1(float M) = 0;
    virtual void SmoothElementsInertia(float k) = 0;
    virtual CPhysicsElement* get_Element(u16 bone_id) = 0;
    virtual CPhysicsElement* get_Element(const shared_str& bone_name) = 0;
    virtual CPhysicsElement* get_Element(LPCSTR bone_name) = 0;
    virtual CPhysicsElement* get_ElementByStoreOrder(u16 num) = 0;
    virtual const CPhysicsElement* get_ElementByStoreOrder(u16 num) const = 0;
    virtual CPhysicsElement* get_PhysicsParrentElement(u16 bone_id) = 0;
    u16 get_ElementsNumber() const override = 0;
    virtual CPHSynchronize* get_ElementSync(u16 element) = 0;
    virtual CPhysicsJoint* get_Joint(u16 bone_id) = 0;
    virtual CPhysicsJoint* get_Joint(const shared_str& bone_name) = 0;
    virtual CPhysicsJoint* get_Joint(LPCSTR bone_name) = 0;
    virtual CPhysicsJoint* get_JointByStoreOrder(u16 num) = 0;
    virtual u16 get_JointsNumber() = 0;
    // Changes how every body of the shell meets others.
    template <typename Change>
    void change_contact_rules(Change change)
    {
        for (u16 i = 0; i < get_ElementsNumber(); ++i)
        {
            CPhysicsElement& element = *get_ElementByStoreOrder(i);
            SPHContactRules rules = element.contact_rules();
            change(rules);
            element.set_contact_rules(rules);
        }
    }
    // Hears of what the body of one bone meets, if there is one.
    virtual void add_BoneContactEvent(u16 bone_id, ContactEventFun* listener) = 0;
    virtual void Disable() = 0;
    virtual void DisableCollision() = 0;
    virtual void EnableCollision() = 0;
    virtual void SetRemoveCharacterCollLADisable() = 0;
    virtual void DisableCharacterCollision() = 0;
    virtual void SetGlTransformDynamic(const Fmatrix& form) = 0;
    // How deep the shell is now in what its bodies meet, but for others of its own holder.
    virtual float sunk() const = 0;
    // Where the shell gets when all of it is moved by so much: it stops at what holds it and slides along it.
    virtual Fvector free_way(const Fvector& way) const = 0;
    virtual CPhysicsElement* NearestToPoint(const Fvector& point, NearestToPointCallback* cb = nullptr) = 0;
    virtual void build_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map = nullptr) = 0;
    virtual void preBuild_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map = nullptr) = 0;
    virtual void Build(bool disable = false) = 0;
    virtual void ActivatingBonePoses(IKinematics& K) = 0;

    // It flies: a door stops it, and the bushes it goes through do not slow it down.
    virtual void SetThrown() = 0;

    virtual void RunSimulation(bool place_current_forms = true) = 0;
    virtual void UpdateRoot() = 0;
    virtual void ZeroCallbacks() = 0;
    virtual void ResetCallbacks(u16 id) = 0;
    virtual void SetCallbacks() = 0;
    virtual void EnabledCallbacks(BOOL val) = 0;
    virtual void ToAnimBonesPositions() = 0;
    virtual bool AnimToVelocityState(float dt, float l_limit, float a_limit) = 0;
    virtual Fmatrix& ObjectInRoot() = 0;
    virtual void ObjectToRootForm(const Fmatrix& form) = 0;
    ~CPhysicsShell() override;
    // build_FromKinematics		in returns elements  & joint pointers according bone IDs;

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// Implementation creator
CPhysicsJoint* P_create_Joint(
    CPhysicsJoint::enumType type, CPhysicsElement* first, CPhysicsElement* second);
CPhysicsElement* P_create_Element();
CPhysicsShell* P_create_Shell();
CPhysicsShell* P_build_Shell(IPhysicsShellHolder* obj, bool not_active_state, LPCSTR fixed_bones);
CPhysicsShell* P_build_Shell(IPhysicsShellHolder* obj, bool not_active_state, xr_vector<u16>& fixed_bones);
CPhysicsShell* P_build_Shell(
    IPhysicsShellHolder* obj, bool not_active_state, BONE_P_MAP* bone_map, LPCSTR fixed_bones);

extern "C" CPhysicsShell* P_build_Shell(
    IPhysicsShellHolder* obj, bool not_active_state, BONE_P_MAP* bone_map = nullptr, bool not_set_bone_callbacks = false);

CPhysicsShell* P_build_SimpleShell(IPhysicsShellHolder* obj, float mass, bool not_active_state);
void ApplySpawnIniToPhysicShell(CInifile const* ini, CPhysicsShell* physics_shell, bool fixed);
void fix_bones(LPCSTR fixed_bones, CPhysicsShell* shell);

extern "C" void destroy_physics_shell(CPhysicsShell*& p);

struct NearestToPointCallback
{
    virtual bool operator()(CPhysicsElement* e) = 0;
};
void phys_shell_verify_object_model(IPhysicsShellHolder& O);

