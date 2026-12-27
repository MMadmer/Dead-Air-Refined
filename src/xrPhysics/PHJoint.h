#pragma once

#include "PhysicsShell.h"
#include "Solver/SolverJoint.h"

class CPHShell;
class CPHElement;
class CPHElementShape;
class CPHJointDestroyInfo;

// Holds two elements of a shell together. It is made by the solver when the shell begins to be simulated: until then
// it is what has been set.
class CPHJoint : public CPhysicsJoint
{
    struct SPHAxis
    {
        eVs vs{vs_first}; // coordinate system of the direction
        Fvector direction{0.f, 0.f, 1.f};
        Solver::JointLimits limits{Solver::JointLimits::none()};
        Solver::JointLimits live_limits{Solver::JointLimits::none()}; // what the solver was told
        float force{}; // max force of the motor
        float velocity{}; // the velocity it achieves
        float spring{1.f}, damping{1.f}; // by those of the world
        Solver::JointDrive muscle; // felt in the place of the two above while the joint is one
    };

    // An axis as the solver has it. The game counts angles and speeds of the first element against the second one, the
    // solver of the second against the first.
    struct SolverAxis
    {
        u32 number;
        float aim; // the solver's axis points by the game's one ...
        float sense; // ... and its angles go by the game's
    };

    u16 m_bone_id{u16(-1)};
    CPHElement* pFirst_element;
    CPHElement* pSecond_element;
    CPHElementShape* pFirstShape{};
    CPHShell* pShell{};
    Solver::JointId m_joint{Solver::JointId::none};
    bool m_from_world{}; // its first element was fixed when it was joined: its angles go the other way, whatever became of it
    CPhysicsJoint** m_back_ref{};
    CPHJointDestroyInfo* m_destroy_info{};
    xr_vector<SPHAxis> axes;
    Fvector anchor{};
    eVs vs_anchor{vs_first};
    float m_spring{1.f}, m_damping{1.f};
    bool m_muscle{};

public:
    CPHJoint(enumType type, CPhysicsElement* first, CPhysicsElement* second);
    ~CPHJoint() override;

    CPhysicsElement* PFirst_element() override;
    CPhysicsElement* PSecond_element() override;
    CPHElement* PFirstElement() { return pFirst_element; }
    CPHElement* PSecondElement() { return pSecond_element; }
    u16 BoneID() override { return m_bone_id; }
    void SetBoneID(u16 bone_id) override { m_bone_id = bone_id; }
    void SetBackRef(CPhysicsJoint** j) override;
    void SetShell(CPHShell* p) { pShell = p; }
    // The shape of the first element the joint goes with when that breaks.
    CPHElementShape*& RootShape() { return pFirstShape; }
    bool IsWheelJoint() override { return eType == hinge2; }
    bool IsHingeJoint() override { return eType == hinge; }

    void Create() override { bActive = true; }
    void RunSimulation() override;
    void Activate() override;
    void Deactivate() override;
    // Holds the second element to another first one from where the two stand now.
    void ReattachFirstElement(CPHElement* new_element);

    void SetAnchor(const Fvector& position) override { SetAnchor(position.x, position.y, position.z); }
    void SetAnchorVsFirstElement(const Fvector& position) override
    {
        SetAnchorVsFirstElement(position.x, position.y, position.z);
    }
    void SetAnchorVsSecondElement(const Fvector& position) override
    {
        SetAnchorVsSecondElement(position.x, position.y, position.z);
    }
    void SetAnchor(const float x, const float y, const float z) override { set_anchor(vs_global, {x, y, z}); }
    void SetAnchorVsFirstElement(const float x, const float y, const float z) override
    {
        set_anchor(vs_first, {x, y, z});
    }
    void SetAnchorVsSecondElement(const float x, const float y, const float z) override
    {
        set_anchor(vs_second, {x, y, z});
    }
    void GetAnchorDynamic(Fvector& anchor) override;

    u16 GetAxesNumber() override { return u16(axes.size()); }
    void SetAxisDir(const Fvector& orientation, const int axis_num) override
    {
        SetAxisDir(orientation.x, orientation.y, orientation.z, axis_num);
    }
    void SetAxisDirVsFirstElement(const Fvector& orientation, const int axis_num) override
    {
        SetAxisDirVsFirstElement(orientation.x, orientation.y, orientation.z, axis_num);
    }
    void SetAxisDirVsSecondElement(const Fvector& orientation, const int axis_num) override
    {
        SetAxisDirVsSecondElement(orientation.x, orientation.y, orientation.z, axis_num);
    }
    // A joint that holds already turns about this direction of the world from now on.
    void SetAxisDir(const float x, const float y, const float z, const int axis_num) override;
    void SetAxisDirVsFirstElement(const float x, const float y, const float z, const int axis_num) override
    {
        set_axis_dir(vs_first, {x, y, z}, axis_num);
    }
    void SetAxisDirVsSecondElement(const float x, const float y, const float z, const int axis_num) override
    {
        set_axis_dir(vs_second, {x, y, z}, axis_num);
    }
    void GetAxisDirDynamic(int num, Fvector& axis) override;

    void SetLimits(const float low, const float high, const int axis_num) override;
    void GetLimits(float& lo_limit, float& hi_limit, int axis_num) override;
    float GetAxisAngle(int axis_num) override;
    float GetAxisAngleRate(int axis_num) override;

    // Whether something holds it in a pose; what is set with the calls below lasts all the same and is felt after that.
    bool is_muscle() const { return m_muscle; }
    // Whether it can be one: it turns about axes that are told of.
    bool can_hold() const { return eType == hinge || eType == full_control; }
    // It pulls its second element to where that would stand so in the frame of the first one. `beyond` is all that hangs
    // on it and `rest` what that hangs from, both in the world.
    void hold(const Fmatrix& second, const Solver::Mass& beyond, const Solver::Mass& rest, float frequency, float most);
    void let_go();

    void SetForceAndVelocity(const float force, const float velocity = 0.f, const int axis_num = -1) override;
    void SetForce(const float force, const int axis_num = -1) override;
    void SetVelocity(const float velocity = 0.f, const int axis_num = -1) override;
    void GetMaxForceAndVelocity(float& force, float& velocity, int axis_num) override;

    // Only a wheel gives way by them, on its spring: any other joint is rigid.
    void SetAxisSDfactors(float spring_factor, float damping_factor, int axis_num) override;
    void SetJointSDfactors(float spring_factor, float damping_factor) override;
    void GetAxisSDfactors(float& spring_factor, float& damping_factor, int axis_num) override;
    void GetJointSDfactors(float& spring_factor, float& damping_factor) override;

    // Breaking
    void SetBreakable(float force) override;
    bool isBreakable() override { return !!m_destroy_info; }
    CPHJointDestroyInfo* JointDestroyInfo() override { return m_destroy_info; }
    // Whether a breakable joint has given way in the last step.
    bool UpdateBreaking();
    void ClearDestroyInfo();

    // Of a wheel, for the vehicle that carries it.
    bool joined() const { return m_joint != Solver::JointId::none; }
    // While it holds nothing it goes on telling how the two elements stand.
    void set_holding(bool holds);
    Solver::JointSpring spring_for_solver() const;
    // About a direction of the world, rad.
    Solver::JointLimits steering_limits(const Fvector& about) const;

private:
    // The axes that turn or slide; none of a ball.
    u32 used_axes() const;
    void LimitAxisNum(int& axis_num) const;
    // The axis of a number, null where the number names none or the joint has none.
    const SPHAxis* axis_of(int axis_num) const;
    SolverAxis solver_axis(u32 axis) const;
    Fvector to_world(eVs vs, const Fvector& direction) const;
    void set_anchor(eVs vs, const Fvector& position);
    void set_axis_dir(eVs vs, const Fvector& direction, int axis_num);

    void join(const Fvector& at, const std::array<Fvector, Solver::JointDesc::most_axes>& directions);
    Solver::JointLimits limits_for_solver(u32 axis) const;
    Solver::JointDrive drive_for_solver(u32 axis) const;
    void limits_changed(u32 axis, const Solver::JointLimits& limits);
    void drive_changed(u32 axis);
    // An axis, or all of them for -1.
    template <typename Change>
    void change_axes(int axis_num, Change change);
    // The solver wakes what a joint holds when anything of it changes; an element that sleeps goes on sleeping.
    template <typename Change>
    void change_joint(Change change);
};
