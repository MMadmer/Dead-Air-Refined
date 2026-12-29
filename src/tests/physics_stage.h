// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The stage of the physics suites: a physics world without a game. Ground out of triangles, bodies out of bones, characters
// moved the way the game moves them, and the record of a scene.
//
// A scene writes quantities with the tolerance they are held to (golden/physics/<scene>.txt): rates and end states, what the
// player would notice, valid for any solver. The line "trace" is the checksum of every state of every step: it holds a
// change that is not meant to touch the simulation to the same bits, and is recorded anew with one that is.
#pragma once

#include "xrCore/xrCore.h"
#include "xrCore/Animation/Bone.hpp"
#include "Include/xrRender/Kinematics.h"
#include "xrCDB/ISpatial.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/device.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/IColisiondamageInfo.h"
#include "xrPhysics/IPHCapture.h"
#include "xrPhysics/IPHWorld.h"
#include "xrPhysics/IPhysicsShellHolder.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrPhysics/PHCharacter.h"

#include "check.h"

#include <cinttypes>
#include <memory>
#include <vector>

namespace physics_stage
{
inline Fvector vec(float x, float y, float z) { return Fvector().set(x, y, z); }
constexpr float frame_time = 1.f / 60.f;

// The materials of the stage: the numbers of the game's library (gamemtl.xr).
enum Material : u16
{
    mConcrete,
    mMetal,
    mBricks,
    mGlass,
    mEarthSlide,
    mBush,
    mWoodBox,
    mBarrel,
    mCarBody,
    mCarWheel,
    mCorpse,
    mActor,
    mHuman,
    mIronBall,
    mFake,
    mCount
};
void load_materials();

// Static geometry. Every face looks away from the inside of what it belongs to; a floor looks up.
struct Ground
{
    xr_vector<Fvector> verts;
    xr_vector<CDB::TRI> tris;

    void quad(Fvector a, Fvector b, Fvector c, Fvector d, u16 material);
    // A square floor of 5 m faces around a point.
    void floor(const Fvector& center, float half, u16 material);
    void box(const Fvector& lo, const Fvector& hi, u16 material);
    // A slope that rises along +z from `from`, as long as `length` on the ground.
    void slope(const Fvector& from, float half_width, float length, float degrees, u16 material);
    // Steps that rise along +z.
    void stairs(const Fvector& from, float half_width, float rise, float run, int count, u16 material);
};

// A skeleton of bones with physics shapes, in the pose it is bound in.
class Skeleton final : public IKinematics
{
public:
    Skeleton() = default;
    ~Skeleton();

    // `at` is the bone's place in its parent.
    CBoneData& add(pcstr name, int parent, const Fvector& at, float mass, u16 material);
    static void box(CBoneData& bone, const Fvector& half, const Fvector& center = {});
    static void sphere(CBoneData& bone, float radius, const Fvector& center = {});
    static void cylinder(CBoneData& bone, float radius, float height, const Fvector& direction, const Fvector& center = {});
    static void joint(CBoneData& bone, EJointType type, float friction = 0.f);
    static void limit(CBoneData& bone, int axis, float lo_degrees, float hi_degrees);
    // The places of the bones once all are there.
    void bind();
    void user_data(pcstr ini);

    xr_vector<CBoneData*> bones;
    xr_vector<CBoneInstance> instances;

private:
    std::unique_ptr<CInifile> m_user_data;
    BoneSet m_visible;
    u32 m_visible_stamp{1};
    u16 m_root{};
    Fbox m_box{};

public:
    void PlaceBones(float) override {}
    void Bone_GetAnimPos(Fmatrix& pos, u16 id, u8, bool, std::span<const poses::Layer>, float) override
    {
        pos = instances[id].mTransform;
    }
    bool PickBone(const Fmatrix&, pick_result&, float, const Fvector&, const Fvector&, u16) override { return false; }
    void EnumBoneVertices(SEnumVerticesCallback&, u16) override {}
    std::shared_ptr<const xr_vector<SkinPoint>> SkinPoints() override { return std::make_shared<const xr_vector<SkinPoint>>(); }
    u16 LL_BoneID(LPCSTR name) override;
    u16 LL_BoneID(const shared_str& name) override { return LL_BoneID(name.c_str()); }
    LPCSTR LL_BoneName_dbg(u16 id) override { return bones[id]->name.c_str(); }
    CInifile* LL_UserData() override { return m_user_data.get(); }
    accel* LL_Bones() override { return nullptr; }
    CBoneInstance& LL_GetBoneInstance(u16 id) override { return instances[id]; }
    CBoneData& LL_GetData(u16 id) override { return *bones[id]; }
    const IBoneData& GetBoneData(u16 id) const override { return *bones[id]; }
    u16 LL_BoneCount() const override { return u16(bones.size()); }
    u16 LL_VisibleBoneCount() override { return u16(bones.size()); }
    Fmatrix& LL_GetTransform(u16 id) override { return instances[id].mTransform; }
    const Fmatrix& LL_GetTransform(u16 id) const override { return instances[id].mTransform; }
    // Nothing is drawn here.
    const Fmatrix& LL_GetTransform_R(u16) const override { return Fidentity; }
    Fobb& LL_GetBox(u16 id) override { return bones[id]->obb; }
    const Fbox& GetBox() const override { return m_box; }
    void LL_GetBindTransform(xr_vector<Fmatrix>&) override {}
    int LL_GetBoneGroups(xr_vector<xr_vector<u16>>&) override { return 0; }
    u16 LL_GetBoneRoot() override { return m_root; }
    void LL_SetBoneRoot(u16 id) override { m_root = id; }
    BOOL LL_GetBoneVisible(u16 id) const override { return m_visible.test(id); }
    void LL_SetBoneVisible(u16 id, BOOL visible, BOOL recursive) override;
    const BoneSet& LL_GetBonesVisible() const override { return m_visible; }
    void LL_SetBonesVisible(const BoneSet& shown) override { m_visible = shown, ++m_visible_stamp; }
    void LL_LoadBonesVisible(u64 saved) override { m_visible.set_word(0, saved), ++m_visible_stamp; }
    const xr_vector<Strand>& LL_Strands(u16) override
    {
        static const xr_vector<Strand> none;
        return none;
    }
    void LL_Tear(const BoneSet&, std::span<const std::pair<u16, u16>>) override {}
    u32 LL_GetBonesVisibleStamp() const override { return m_visible_stamp; }
    void CalculateBones(BOOL) override {}
    void CalculateBones_Invalidate() override {}
    void AskPose() override {}
    void FollowPose(IKinematics*) override {}
    void HoldPose(bool) override {}
    // No motion plays here, so nothing stands over the motions.
    poses::LayerId AddLayer(const poses::Layer&) override { return {}; }
    void SetLayer(poses::LayerId, const Fmatrix&) override {}
    void WeighLayer(poses::LayerId, poses::LayerWeight, const BlendRef&) override {}
    void WeighLayer(poses::LayerId, float) override {}
    void RemoveLayer(poses::LayerId& id) override { id = {}; }
    void ClearLayers() override {}
    void Callback(UpdateCallback, void*) override {}
    void SetUpdateCallback(UpdateCallback) override {}
    void SetUpdateCallbackParam(void*) override {}
    UpdateCallback GetUpdateCallback() override { return nullptr; }
    void* GetUpdateCallbackParam() override { return nullptr; }
    IRenderVisual* dcast_RenderVisual() override { return nullptr; }
    IKinematicsAnimated* dcast_PKinematicsAnimated() override { return nullptr; }
};

// What owns a shell or a character: the object of the game, without the game.
class Body : public IPhysicsShellHolder
{
public:
    Body();
    ~Body() override;

    // The shell of the skeleton, standing at `at`.
    CPhysicsShell* build(const Fvector& at, bool asleep = false, float yaw_degrees = 0.f);
    void remove();
    // Gives the whole shell a motion, awake.
    void throw_at(const Fvector& linear, const Fvector& angular = {0.f, 0.f, 0.f});

    Fvector position() const;
    Fvector velocity() const;
    // The element of a bone.
    CPhysicsElement& part(pcstr bone);
    static Fvector center(const CPhysicsElement& element) { return element.mass_Center(); }

    Skeleton skeleton;
    CPhysicsShell* shell{};
    IPHCapture* capture{};
    Fmatrix xform{};

    Fmatrix& ObjectXFORM() override { return xform; }
    Fvector& ObjectPosition() override { return xform.c; }
    LPCSTR ObjectName() const override { return "stage"; }
    LPCSTR ObjectNameVisual() const override { return "stage"; }
    LPCSTR ObjectNameSect() const override { return "stage"; }
    bool ObjectGetDestroy() const override { return false; }
    ICollisionHitCallback* ObjectGetCollisionHitCallback() override { return nullptr; }
    u16 ObjectID() const override { return m_id; }
    IGameObject* IObject() override { return nullptr; }
    ICollisionForm* ObjectCollisionModel() override { return nullptr; }
    IKinematics* ObjectKinematics() override { return &skeleton; }
    IDamageSource* ObjectCastIDamageSource() override { return nullptr; }
    void ObjectProcessingDeactivate() override {}
    void ObjectProcessingActivate() override {}
    void ObjectSpatialMove() override {}
    CPhysicsShell*& ObjectPPhysicsShell() override { return shell; }
    void enable_notificate() override {}
    bool has_parent_object() override { return false; }
    void on_physics_disable() override {}
    IPHCapture* PHCapture() override { return capture; }
    bool IsInventoryItem() override { return false; }
    bool IsActor() override { return false; }
    bool IsCollideWithBullets() override { return true; }
    void HideAllWeapons(bool) override {}
    CPHSoundPlayer* ObjectPhSoundPlayer() override { return nullptr; }
    ICollisionDamageReceiver* ObjectPhCollisionDamageReceiver() override { return nullptr; }
    void BonceDamagerCallback(float&) override {}

private:
    u16 m_id;
};

// A character with the numbers of the game's actor or of its stalkers, moved every frame as CPHMovementControl moves one.
class Walker
{
public:
    enum Kind
    {
        actor,
        ai
    };
    Walker(Kind kind, const Fvector& at, float height = 1.8f);
    ~Walker();

    // What a frame asks for: a velocity (m/s) and a jump. The world steps after it.
    void ask(const Fvector& velocity, bool jump = false);
    Fvector position() const;
    Fvector velocity() const;
    bool on_ground() const { return character->CheckInvironment() == peOnGround; }
    // The speed of the last frame's hardest contact: what the damage of a landing is made of.
    float contact_speed() const { return m_contact_speed; }
    // A frame of a stalker who follows its path without the solver: the character is put to a place and pushed out of what
    // is there. False when the place could not be taken.
    bool place(const Fvector& at) { return character->TryPosition(at); }
    // A frame of one who is led along its path with somebody near: from place to place, and by the steps of the world
    // where the place is refused. False then.
    bool lead(const Fvector& velocity);

    Body body;
    CPHCharacter* character;

private:
    Kind m_kind;
    float m_contact_speed{};
    u16 m_last_material{GAMEMTL_NONE_IDX};
};

// The world and the record of one scene.
class Stage
{
public:
    Stage(const char* scene, const Ground& ground);
    ~Stage();

    // A frame of the game; `before` is what it does with its characters.
    void frame(float dt = frame_time);
    void run(float seconds);
    // Runs until the shell sleeps; the seconds it took, or `limit`.
    float settle(CPhysicsShell& shell, float limit);

    void value(const char* quantity, float is, float tolerance);
    void holds(const char* quantity, bool is) { value(quantity, is ? 1.f : 0.f, 0.f); }
    void watch(const CPhysicsShell& shell) { m_shells.push_back(&shell); }
    void watch(const Walker& walker) { m_walkers.push_back(&walker); }
    // Nothing of the watched things is looked at any more: they are about to go.
    void forget();
    void trace(const void* data, size_t size);

private:
    struct Value
    {
        std::string name;
        float is, tolerance;
    };
    std::string m_scene;
    std::vector<Value> m_values;
    std::vector<const CPhysicsShell*> m_shells;
    std::vector<const Walker*> m_walkers;
    u64 m_trace{0xcbf29ce484222325ull};
    SpatialIndex m_objects{"Stage objects"};
    CObjectSpace m_space{&m_objects};
};
} // namespace physics_stage
