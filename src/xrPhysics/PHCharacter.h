// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The body of a walking creature: the actor's and everybody else's (docs/dead-air/ENGINE_ARCHITECTURE.md, section 5).
#pragma once

#include "Bearers.h"
#include "ContactEvents.h"
#include "ElevatorState.h"
#include "IPhysicsShell.h"
#include "OnFeet.h"
#include "PHCharacterDamage.h"
#include "PhysicsExternalCommon.h"
#include "Common/world/BodyFrame.h"
#include "Solver/SolverRest.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "PHSynchronize.h"
#include <array>
#include <memory>
#include <optional>

namespace Solver
{
enum class BodyId : u32;
class Walker;
class World;
struct Part;
struct Touch;
} // namespace Solver

// It goes by the forces of its owner's will, of its weight and of what it stands on, in a frame of its own: "up" is the
// frame's, and no component y is read here. Its forms are swept over what stands (Solver::Walker), and among what moves
// freely it is one of the bodies of the solver.
//
// Sizes are the full sides of the box the character fits in, its foot in the middle of the lower side: a ball for the
// foot, a cylinder over it and a ball for the head. A place is the place of the foot.
class CPHCharacter final : public CPHSynchronize, public IPhysicsElement
{
public:
    enum class Kind : u8
    {
        actor, // led by a player: keeps its distance to the others and is hurt by falls
        creature
    };

    explicit CPHCharacter(Kind kind);
    ~CPHCharacter() override;

    // Life. What is set before the character exists holds once it does.
    void Create(const Fvector& sizes);
    void Destroy();
    bool Exists() const { return !!m_walker; }
    void Reinit() { m_damage.Reinit(); }
    void Enable();
    void Disable();
    bool IsEnabled() const { return m_active; }
    void SetPhysicsRefObject(IPhysicsShellHolder* ref_object);
    IPhysicsShellHolder* PhysicsRefObject() const { return m_contacts.holder; }
    bool IsActor() const { return m_kind == Kind::actor; }

    // Body.
    void SetBox(const Fvector& sizes); // the foot stays
    // The same where there is room for it, which may be a small way aside. Nothing changes when it would still be deeper
    // than that in something.
    bool TryBox(const Fvector& sizes, float deepest);
    // Whether it would do so.
    bool HasRoomFor(const Fvector& sizes, float deepest) { return WayToRoom(sizes, deepest).has_value(); }
    float FootRadius() const { return Exists() ? m_radius : 0.f; }
    float TrunkRadius() const;
    float TrunkHeight() const { return m_trunk + m_radius; } // of the top over the middle of the foot
    float Height() const { return m_trunk + 2.f * m_radius; }
    // As low as it can get, the highest first; none are zeros.
    void SetLowHeights(const std::array<float, 2>& heights) { m_low_heights = heights; }
    // Up from a place and ahead onto something to stand on, as high as it is or lower.
    struct WayOver
    {
        float rise;
        float ahead;
        float height; // of the body
    };
    std::optional<WayOver> FindWayOver(const Fvector& from, const Fvector& ahead, float least) const;
    void SetMas(float mass);
    float Mass() const { return m_mass; }
    // It has its weight while nobody bears it and it holds on to no ladder.
    void SetApplyGravity(bool flag, const void* by) { m_bearers.set(by, !flag); }

    // Place and motion.
    const BodyFrame& Frame() const { return m_frame; }
    void SetPosition(const Fvector& pos);
    void SetUp(const Fvector& up); // at once, about its place; nobody but itself turns one that is active
    void GetPosition(Fvector& vpos) const { vpos = m_frame.position; }
    void IPosition(Fvector& pos) const; // as it is seen in this frame, between two steps
    const Fvector& BodyPosition() const { return m_center; } // the middle of the foot
    void GetFootCenter(Fvector& vpos) const { vpos = m_center; }
    void DeathPosition(Fvector& deathPos) const;
    // Goes straight there at once, if no body is in the way; as far as it gets otherwise. What leads a character so has
    // its own ideas of the level, and the level is not asked. One that has been struck, that touches a free body or that
    // the actor holds off goes by the steps of the world, until its owner has asked about the blow and it stands free.
    bool TryPosition(const Fvector& pos);
    // Whoever leads it has it there, in no step of the world: what the last one found under it bears it no more.
    void LeadTo(const Fvector& pos);
    // Where it would get by a way; it stays where it is.
    Fvector FreeWay(const Fvector& way);
    void SetVelocity(Fvector vel);
    // The same, and nothing it did before counts any more.
    void StartAnew(const Fvector& vel);
    void GetVelocity(Fvector& vvel) const { vvel = m_frame.velocity; }
    // Of what it does by itself, against what bears it. A creature that goes by the steps of the world is as fast as it
    // has got on in the last of them, whatever it was given.
    Fvector OwnVelocity() const;
    void ApplyImpulse(const Fvector& dir, float P);
    void ApplyForce(const Fvector& force);
    void ApplyForce(const Fvector& dir, float force) { ApplyForce(Fvector().mul(dir, force)); }

    // Control.
    void SetAcceleration(Fvector accel);
    const Fvector& ControlAccel() const { return m_acceleration; }
    void SetMaximumVelocity(float vel) { m_max_velocity = vel; }
    void SetJupmUpVelocity(float velocity) { m_jump_up_velocity = velocity; }
    void SetAirControlFactor(float factor) { m_air_control = factor; }
    void SetCamDir(const Fvector& cam_dir);
    const Fvector& CamDir() const { return m_cam_dir; }
    // A creature takes the velocity it is given, the actor jumps the way it goes.
    void Jump(const Fvector& jump_velocity);
    bool JumpState() const { return m_jumping || m_jump; }
    // Somebody bears it: its owner leads it by forces alone and not from place to place.
    bool ForcedPhysicsControl() const { return m_bearers.any(); }
    // Holds on to what it goes over, whatever way that looks: over an edge, up a wall, along a ceiling. Its up is that of
    // the surface then, and it falls once it has had nothing to hold on to for a while.
    void SetClinging(bool v);
    CElevatorState* ElevatorState() { return &m_ladder; }
    const CElevatorState* ElevatorState() const { return &m_ladder; }

    // What it stands on.
    EEnvironment CheckInvironment() const;
    // The same as the frame knows it. One who has just lost the ground is still on it.
    SupportKind Bearing() const;
    bool ContactWas() { return std::exchange(m_met_control, false); }
    // What bears it and moves by itself: a lift, a platform, the deck of a vehicle.
    const Fvector& SupportVelocity() const { return m_support.velocity; }
    float SupportTurn() const { return m_support.turn; } // radians a second, as the heading grows
    void GroundNormal(Fvector& norm) const;
    u16 ContactBone() const; // of the object, where the last blow came from
    void SetMaterial(u16 material);
    void SetPLastMaterialIDX(u16* p) { m_last_material = p; }
    const u16& LastMaterialIDX() const { return *m_last_material; }
    u16 InjuriousMaterialIDX() const { return m_injurious_material; }
    void update_last_material(); // for one whose foot does not say

    // Contacts.
    void collision_enable() { SetGhost(false); }
    void collision_disable() { SetGhost(true); }
    // Its owner does not act by himself: it stays where he is.
    bool IsLed() const;
    // The bodies of one object at most.
    void PassThrough(const IPhysicsShellHolder* holder);
    // Whether it shares a place with a body, those it passes through too.
    bool Overlaps(Solver::BodyId body) const;
    ICollisionDamageInfo* CollisionDamageInfo() { return &m_damage; }
    const ICollisionDamageInfo* CollisionDamageInfo() const { return &m_damage; }
    void SetCollisionDamageFactor(float f) { m_damage.own_factor = f; }
    void SetHitType(ALife::EHitType type) { m_damage.SetHitType(type); }

    // The distance the actor keeps to the others: by the type of the other one it has a radius to hold it off with.
    void SetRestrictionType(ERestrictionType rt) { m_new_restriction = m_restriction = rt; }
    ERestrictionType RestrictionType() const { return m_restriction; }
    void SetRestrictorRadius(ERestrictionType rtype, float r);
    void ChooseRestrictionType(ERestrictionType my_type, CPHCharacter& other);
    // Takes the type it has been given since, once there is room for it. False when there is none, and it stays.
    bool UpdateRestrictionType(CPHCharacter* ach);
    void SetObjectRadius(float R) { m_object_radius = R; }
    void SetActorMovable(bool v) { m_actor_movable = v; }

    // A step of the world: the actor's distance to the others, the will and what holds it, before the bodies move; its
    // way, once they have.
    void KeepApart();
    void Tune();
    void Go();
    void Meet(const Solver::Touch& touch); // in the solver's part of the step; one that rests or is led too
    void Arrive();

    // Of an active character: the box the character is in.
    Fbox Bounds() const;

    const Fmatrix& XFORM() const override;
    void get_LinearVel(Fvector& velocity) const override { velocity = m_frame.velocity; }
    void get_AngularVel(Fvector& velocity) const override { velocity.set(0.f, 0.f, 0.f); }
    void get_Box(Fvector& sz, Fvector& c) const override;
    Fvector mass_Center() const override { return m_center; }
    u16 numberOfGeoms() const override { return 0; }
    const IPhysicsGeometry* geometry(u16) const override { return nullptr; }

    void get_State(SPHNetState& state) override;
    void set_State(const SPHNetState& state) override;
    void cv2obj_Xfrom(const Fquaternion&, const Fvector&, Fmatrix&) override {}
    void cv2bone_Xfrom(const Fquaternion&, const Fvector&, Fmatrix&) override {}

private:
    static constexpr Solver::BodyId nobody{u32(-1)};

    enum class Zone : u8
    {
        foot,
        trunk,
        head
    };
    enum class Other : u8
    {
        level, // and what stands like it
        body,
        character
    };

    // What it stands at from the end of a step to the next one.
    struct Contact
    {
        Solver::BodyId body{nobody};
        Fvector point, normal; // into the character
        Fvector velocity{}; // of the other at the point
        Fvector rubbed{}; // by the friction in this step
        float pressed{};
        float friction{};
        u16 material{};
        Zone zone{};
        Other other{};
        bool loose{}; // held apart by the solver, which leaves the friction
    };

    // What bears it.
    struct Support
    {
        Solver::BodyId body{nobody};
        Fvector velocity{};
        float turn{};
    };

    Solver::World& Bodies() const;
    std::array<Solver::Part, 3> Parts(float trunk) const;
    // From where it stands to where a body of these sizes may.
    std::optional<Fvector> WayToRoom(const Fvector& sizes, float deepest);
    void SetSizes(const Fvector& sizes);
    void Reshape();
    void SetRules();
    void SetGhost(bool ghost);
    void Stand(const Fvector& at); // at once
    void Center() { m_center.mad(m_frame.position, m_frame.up, m_radius); }
    void Carry(const Fvector& fall); // the body the solver knows it by
    void Show(); // the place it is at, without a way there
    void Rest(); // where it has been led to
    Fvector Borne(const Fvector& velocity) const { return Fvector().sub(velocity, m_support.velocity); }

    // PHCharacterContacts.cpp
    void ForgetContacts();
    void LookAround();
    void FindContacts();
    void Found(const Solver::Touch& touch);
    void Struck(const Contact& contact, float own, float other, float other_mass, IPhysicsShellHolder* holder);
    void FindLadders();
    void Judge();
    void Hold(Fvector& velocity);
    Zone ZoneOf(const Fvector& point) const;
    Contact ContactWith(const Solver::Touch& touch, bool first) const;
    Support BearingOf(const Contact& contact) const;
    void StepsOn(u16 contact_material, u16 foot_material);
    void SlowedBy(u16 material, const Fvector& normal);
    void SlowDown();

    // PHCharacterMotion.cpp
    void UpdateSupport();
    void Decide(); // what holds it and what it can do
    void AddControl();
    void AddJumpControl(const Fvector& velocity);
    Fvector ControlForce();
    Fvector Will() const; // its acceleration along what it stands on
    Fvector Weight() const;
    Fvector Limited(const Fvector& velocity) const;
    float StepHeight() const;
    bool GroundRises(const Fvector& way) const;
    bool Slips() const;
    bool EndStep(); // false once it is to stop

    // PHCharacterCling.cpp
    bool Upright() const;
    bool HoldsOn() const { return m_clings && m_let_go <= 0.f && !JumpState(); }
    void Cling();
    bool FindSurface(Fvector& normal) const;
    void TurnUp(const Fvector& up);

    // PHCharacterRestrictors.cpp
    void GiveWay(const Fvector& velocity, const Fvector& way); // in the step that begins
    void StepAside(const Fvector& way); // at once, as far as there is room
    // As it is, or once the other one has gone some way.
    float RestrictorDepth(
        ERestrictionType type, const CPHCharacter& other, Fvector& away, const Fvector& gone = {}) const;
    bool HeldOff(const Fvector& way) const; // by the actor, whom it wakes when it does not give way to him

    const Kind m_kind;

    BodyFrame m_frame; // the velocity is that in the world
    Fvector m_center{}; // of the foot
    float m_radius{}, m_trunk{}; // between the middles of the two balls
    float m_height{}; // it was created with
    std::array<float, 2> m_low_heights{};
    float m_mass{g_on_feet->mass};
    u16 m_material{GAMEMTL_NONE_IDX};

    std::unique_ptr<Solver::Walker> m_walker;
    Solver::BodyId m_presence{nobody};
    SPHContactOwner m_contacts;
    xr_vector<Contact> m_held;
    xr_vector<Contact> m_met; // by the solver, in the step in progress
    Fvector m_out{}; // of the ladders it is in, which it is not swept against
    Fvector m_aside{}; // out of the restrictor, in the step in progress
    CElevatorState m_ladder;
    CPHCharacterDamage m_damage;
    Solver::RestTest m_rest;

    // Motion.
    Fvector m_force{}; // for the next step
    Fvector m_wish{}; // the velocity it had for the step before what it stands at took its part
    Fvector m_from{}; // where the step began
    Fvector m_last_move{};
    Fvector m_safe_position{}, m_safe_velocity{};
    Fvector m_shown[2]{};
    float m_lag{}; // how far under itself it is shown after a climb
    bool m_active{};
    Bearers m_bearers;
    bool m_look{}; // it does not know what it stands at
    bool m_may_sleep{}; // with the free bodies it stands at, once the solver finds them all at rest

    // Control.
    Fvector m_acceleration{};
    Fvector m_cam_dir{0.f, 0.f, 1.f};
    float m_max_velocity{g_on_feet->speed};
    float m_jump_up_velocity{g_on_feet->jump};
    float m_air_control{};
    Fvector m_jump_velocity{};
    Fvector m_impulse{};
    u64 m_impulse_end{u64(-1)};
    bool m_external_impulse{};

    // State. Of a pair, the second one is that of the step before.
    Support m_support, m_ground;
    Fvector m_ground_normal{0.f, 1.f, 0.f}; // the last there was
    Fvector m_depart_position{}, m_jump_position{};
    float m_friction{};
    bool m_contact{}, m_was_contact{};
    bool m_control{}, m_was_control{};
    bool m_on_ground{}, m_ground_found{}, m_wall_found{};
    bool m_lost_control{true}, m_lost_ground{true}, m_met_control{};
    bool m_jump{}, m_jumping{};

    // Clinging.
    bool m_clings{};
    float m_let_go{}; // s, without a surface

    // Materials.
    u16 m_own_last_material{GAMEMTL_NONE_IDX};
    u16* m_last_material{&m_own_last_material};
    u16 m_injurious_material{GAMEMTL_NONE_IDX};
    u16 m_foot_material{GAMEMTL_NONE_IDX};
    u16 m_slide_material{GAMEMTL_NONE_IDX};
    u16 m_picked_material{GAMEMTL_NONE_IDX};
    Fvector m_picked_at{};
    bool m_material_open{true}; // no contact of the step has said yet what is under the foot
    float m_slow{}; // by what it goes through or over: the share its lift does not take
    Fvector m_slow_normal{}; // none of what lets it through

    // Restrictors.
    float m_restrictors[3]{g_on_feet->keeps_apart, g_on_feet->keeps_apart, g_on_feet->keeps_apart};
    ERestrictionType m_restriction{rtNone}, m_new_restriction{rtNone};
    float m_object_radius{-1.f};
    bool m_actor_movable{true};
};
