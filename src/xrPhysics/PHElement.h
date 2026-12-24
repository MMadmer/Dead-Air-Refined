#pragma once

#include <array>

#include "ContactEvents.h"
#include "PHDefs.h"
#include "PHElementShape.h"
#include "PHFracture.h"
#include "PhysicsCommon.h"
#include "PhysicsShell.h"

#include "xrServerEntities/PHSynchronize.h"

struct SPHImpact;
class CPHShell;

// A rigid part of a shell: a body of the solver in the frame of its bone.
class CPHElement : public CPhysicsElement, public CPHSynchronize
{
    friend class CPHFracturesHolder;

    using SHAPE_STORAGE = xr_vector<xr_unique_ptr<CPHElementShape>>;

    // Where the center of mass was after a step.
    struct Pose
    {
        Fvector middle;
        Fquaternion turn;
    };

    // What the body is while the solver does not hold it, from build() to RunSimulation(); the velocities of an
    // animated one as well.
    struct Kept
    {
        Fmatrix place{Fidentity};
        Fvector velocity{}, turning{};
        Fvector force{}, torque{};
    };

    // A wheel this element goes on: its body stands where the wheel is and holds nothing.
    struct Carried
    {
        CPHElement* element;
        Fmatrix place; // where it weighs, in this element's frame
        Solver::Part guard; // what meets things there in its stead
    };

    enum
    {
        flActive = 1 << 0,
        flActivating = 1 << 1,
        flUpdate = 1 << 2,
        flAwakeOnStep = 1 << 3,
        flFixed = 1 << 4,
        flAnimated = 1 << 5, // stands where its bone does, and its velocities are only told
        flLed = 1 << 6, // goes where Lead() tells it
        flStands = 1 << 7, // the body sleeps and mXFORM is where it stands
        flWeightless = 1 << 8,
    };

    Solver::BodyId m_body{Solver::BodyId::none};
    Solver::Mass m_mass;
    Solver::Mass m_whole_mass; // of the body: with what it carries
    Solver::Air m_air;
    SAllDDOParams m_rest{worldDisablingParams.objects_params};
    Kept m_kept;
    std::array<Pose, 2> m_poses{}; // the later one last
    SHAPE_STORAGE m_shapes;
    u16 m_material;
    SPHContactOwner m_contacts;
    CPHElement* m_parent_element{};
    xr_vector<Carried> m_carried;
    CPHElement* m_carrier{};
    CPHShell* m_shell{};
    CPHFracturesHolder* m_fractures_holder{};
    Flags16 m_flags{};
    // Wind on the body: sampled from the environment a few times a second, applied every step.
    Fvector m_wind_ms{};
    float m_wind_stamp{-1.f};
    // What pose_bone() has done with a place that is no place. Of each element: one thread poses a skeleton at a time.
    u64 m_invalid_pose_report_step{};
    u32 m_invalid_pose_contained{};

public:
    CPHElement();
    ~CPHElement() override;

    // Geometry
    void add_Sphere(const Fsphere& V) override;
    void add_Box(const Fobb& V) override;
    void add_Cylinder(const Fcylinder& V) override;
    void add_Shape(const SBoneShape& shape) override { add_Shape(shape, Fidentity); }
    void add_Shape(const SBoneShape& shape, const Fmatrix& offset) override;
    CPHElementShape* last_shape() { return m_shapes.empty() ? nullptr : m_shapes.back().get(); }
    CPHElementShape* Shape(u16 num);
    CPHElementShape* ShapeByBoneID(u16 bone_id);
    u16 ShapeNumber(const CPHElementShape* shape) const; // -1 for one of another element
    const IPhysicsGeometry* geometry(u16 i) const override { return m_shapes[i].get(); }
    u16 numberOfGeoms() const override { return u16(m_shapes.size()); }
    bool has_geoms() override { return !m_shapes.empty(); }
    void take_geometry(CPhysicsElement& from, xr_vector<IPhysicsGeometry*>& taken) override;
    void drop_geometry(xr_vector<IPhysicsGeometry*>& taken) override;
    void SetMaterial(u16 m) override;
    void SetMaterial(LPCSTR m) override { SetMaterial(GMLib.GetMaterialIdx(m)); }
    float getVolume() override;
    float getRadius() override { return m_shapes.empty() ? 0.f : m_shapes.back()->radius(); }
    void get_Extensions(const Fvector& axis, float center_prg, float& lo_ext, float& hi_ext) const override;

    // How the body meets others and who hears of it
    void set_ContactCallback(ContactCallbackFun* callback) override;
    void add_ContactEvent(ContactEventFun* listener) override;
    void remove_ContactEvent(ContactEventFun* listener) override;
    const SPHContactRules& contact_rules() const override { return m_contacts.rules; }
    void set_contact_rules(const SPHContactRules& rules) override;
    // Meets others by the common rules again and tells nobody of it.
    void forget_contact_rules();
    void set_PhysicsRefObject(IPhysicsShellHolder* ref_object) override;
    IPhysicsShellHolder* PhysicsRefObject() override { return m_contacts.holder; }
    // The shell is of other classes now.
    void classes_changed();

    // Mass
    const Solver::Mass& Mass() const { return m_mass; }
    void SetMass(const Solver::Mass& mass);
    Fvector mass_Center() const override;
    const Fvector& local_mass_Center() override { return m_whole_mass.center; }
    void setDensity(float M) override;
    float getDensity() override { return m_mass.amount / getVolume(); }
    void setMassMC(float M, const Fvector& mass_center) override;
    void setDensityMC(float M, const Fvector& mass_center) override;
    void set_local_mass_center(const Fvector& mc) override;
    void add_Mass(const SBoneShape& shape, const Fmatrix& offset, const Fvector& mass_center, float mass,
        CPHFracture* fracture = nullptr) override;
    void set_BoxMass(const Fobb& box, float mass) override;
    void setMass(float M) override;
    float getMass() override { return m_mass.amount; }
    void ResetMass(float density);
    void CutVelocity(float l_limit, float a_limit);

    // Rest
    void Disable();
    void Enable() override;
    bool isEnabled() const override { return isActive() && awake(); }
    bool isActive() const override { return !!m_flags.test(flActive); }
    bool isFullActive() const override { return isActive() && !m_flags.test(flActivating); }
    // Whether it moved in the last step, though it may have come to rest in it.
    bool EnabledStateOnStep() const { return awake() || m_flags.test(flAwakeOnStep); }
    void set_DisableParams(const SAllDDOParams& params) override;

    // Updates
    bool AnimToVel(float dt, float l_limit, float a_limit);
    void BoneGlPos(Fmatrix& m, const Fmatrix& BoneTransform) const;
    void ToBonePos(const Fmatrix& BoneTransform);
    // The bone's place becomes the body's: an active shell takes the pose its model is in.
    void ActivatingPos(const Fmatrix& BoneTransform);
    void pose_bone(Fmatrix& place) override; // called from updateCL visual influent
    void PhDataUpdate(float step);
    void PhTune(float step);
    void Update(); // called update CL visual influence

    // Dynamics
    void SetAirResistance(float linear = default_k_l, float angular = default_k_w) override;
    void GetAirResistance(float& linear, float& angular) override;
    void set_DynamicLimits(float l_limit = default_l_limit, float w_limit = default_w_limit) override;
    void set_DynamicScales(float l_scale = default_l_scale, float w_scale = default_w_scale) override;
    void applyImpact(const SPHImpact& impact);
    // `pos` is in the frame of the bone `id`.
    void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id) override;
    void Fix() override;
    void ReleaseFixed() override;
    bool isFixed() override { return !!m_flags.test(flFixed); }
    void SetAnimated(bool v) override;
    // From now on nothing but Lead() moves the body, whatever is in its way; one nobody leads stands.
    void SetLed(bool v);
    void Lead(const Fmatrix& place);
    // The other element is a wheel of this one from now on: a vehicle leads it, it weighs here, and what pushes it
    // pushes this body at that point.
    void carry(CPHElement& wheel, const Fmatrix& place, const Solver::Part& guard);
    void let_go(CPHElement& wheel);
    void applyForce(const Fvector& dir, float val) override { applyForce(dir.x * val, dir.y * val, dir.z * val); }
    void applyForce(float x, float y, float z) override;
    void applyImpulse(const Fvector& dir, float val) override;
    // `pos` is counted from the center of mass along the axes of the body.
    void applyImpulseVsMC(const Fvector& pos, const Fvector& dir, float val) override;
    void applyImpulseVsGF(const Fvector& pos, const Fvector& dir, float val) override;
    void applyGravityAccel(const Fvector& accel) override;
    void getForce(Fvector& force) const;
    void getTorque(Fvector& torque) const;
    void setForce(const Fvector& force) override;
    void setTorque(const Fvector& torque) override;
    void get_LinearVel(Fvector& velocity) const override;
    void get_AngularVel(Fvector& velocity) const override;
    void set_LinearVel(const Fvector& velocity) override;
    void set_AngularVel(const Fvector& velocity) override;
    void GetPointVel(Fvector& res_vel, const Fvector& point) const override;
    void set_ApplyByGravity(bool flag) override;
    bool get_ApplyByGravity() override { return !m_flags.test(flWeightless); }

    // Net
    void get_State(SPHNetState& state) override;
    void set_State(const SPHNetState& state) override;
    void net_Export(NET_Packet& P) override;

    // Position
    // Of the bone, as the body stands now.
    Fmatrix stands_at() const;
    void SetTransform(const Fmatrix& m0) override;
    void TransformPosition(const Fmatrix& form) override;
    void getQuaternion(Fquaternion& quaternion) const;
    void setQuaternion(const Fquaternion& quaternion) override;
    void SetGlobalPositionDynamic(const Fvector& position);
    void GetGlobalPositionDynamic(Fvector* v) override;
    void cv2obj_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform) override;
    void cv2bone_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform) override;
    void InterpolateGlobalTransform(Fmatrix* m) override; // called UpdateCL vis influent
    // mXFORM by the body, unless nothing moved it since.
    void follow_body();
    void InterpolateGlobalPosition(Fvector* v) override;
    void GetGlobalTransformDynamic(Fmatrix* m) const override { *m = stands_at(); }

    // Structure
    CPhysicsShell* PhysicsShell() override;
    CPHShell* PHShell() { return m_shell; }
    void set_ParentElement(CPhysicsElement* p) override { m_parent_element = static_cast<CPHElement*>(p); }
#ifdef DEBUG
    CPhysicsElement* parent_element() override { return m_parent_element; }
#endif
    void SetShell(CPHShell* p);
    // `none` while the solver does not hold it.
    Solver::BodyId body() const { return m_body; }

    // Breaking
    CPHFracturesHolder* FracturesHolder() { return m_fractures_holder; }
    const CPHFracturesHolder* FracturesHolder() const { return m_fractures_holder; }
    bool isBreakable() override { return !!m_fractures_holder; }
    u16 setGeomFracturable(CPHFracture& fracture) override;
    CPHFracture& Fracture(u16 num) override;
    void SplitProcess(ELEMENT_PAIR_VECTOR& new_elements);
    void PassEndGeoms(u16 from, u16 to, CPHElement* dest);
    void ClearDestroyInfo();

    // Activation
    void Activate(const Fmatrix& m0, float dt01, const Fmatrix& m2, bool disable = false) override;
    void Activate(
        const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable = false) override;
    void Activate(bool disable = false, bool not_set_bone_callbacks = false) override;
    void Activate(const Fmatrix& start_from, bool disable = false) override;
    void Deactivate() override;
    void SetBoneCallback();
    void ClearBoneCallback();
    // Gives a part that broke off the shapes it took: `shift_pivot` is the frame they are in, seen from its own bone.
    void InitFromParts(const Fmatrix& shift_pivot, float density, const Fmatrix& place);
    void PresetActive();
    void build(bool disable);
    void RunSimulation();
    void RunSimulation(const Fmatrix& start_from);
    void GetAnimBonePos(Fmatrix& bp);

#ifdef DEBUG
    void dbg_draw_velocity(float scale, u32 color) override;
    void dbg_draw_geometry(float scale, u32 color, Flags32 flags = Flags32().assign(0)) const override;
#endif

private:
    bool simulated() const { return m_body != Solver::BodyId::none; }
    bool awake() const;
    Solver::Motion motion() const;
    SPHContactRules body_rules() const;
    xr_vector<Solver::Part> parts() const;
    xr_vector<Solver::Part> body_parts() const; // with the guards of what it carries
    void add_part(const Solver::Part& part);
    // The solver wakes whatever is changed; a body that sleeps goes on sleeping.
    template <typename Change>
    void change_body(Change change);
    void rules_changed();
    void motion_changed();
    void form_changed();
    void carrier_changed();

    void start();
    void place_body(const Fmatrix& place);
    void set_velocities(const Fvector& velocity, const Fvector& turning);
    // No more than its limits let it speed up by in a step.
    void set_load(Fvector force, Fvector torque);
    // `arm` is counted from the center of mass.
    void add_load(const Fvector& arm, const Fvector& force, const Fvector& torque = {});
    void apply_impulse(const Fvector& arm, const Fvector& dir, float val);
    void ApplyWind();

    Pose pose() const;
    void FillInterpolation();
    void UpdateInterpolation();
    Fvector shift_of_mass(const Fquaternion& turn) const;
    // A place of the bone by one of the center of mass.
    void from_mass_center(Fmatrix& form) const;
    void CalculateBoneTransform(Fmatrix& bone_transform) const;
};

IC CPHElement* cast_PHElement(CPhysicsElement* e) { return static_cast<CPHElement*>(e); }
IC CPhysicsElement* cast_PhysicsElement(CPHElement* e) { return static_cast<CPhysicsElement*>(e); }
