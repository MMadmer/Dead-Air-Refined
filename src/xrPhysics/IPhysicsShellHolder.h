#pragma once
class ICollisionDamageInfo;
class IDamageSource;
class IKinematics;
class CPhysicsShell;
class IPHCapture;
class IPhysicsShellHolder;
class CPHSoundPlayer;
class ICollisionDamageReceiver;
class ICollisionForm;
class IGameObject; //--#SM+#--

class XR_NOVTABLE ICollisionHitCallback
{
public:
    virtual void call(
        IPhysicsShellHolder* obj, float min_cs, float max_cs, float& cs, float& hl, ICollisionDamageInfo* di) = 0;
    virtual ~ICollisionHitCallback() = default;
};

class XR_NOVTABLE IPhysicsShellHolder
{
public:
    virtual ~IPhysicsShellHolder() = 0;
    virtual Fmatrix& ObjectXFORM() = 0;
    virtual Fvector& ObjectPosition() = 0;
    virtual LPCSTR ObjectName() const = 0;
    virtual LPCSTR ObjectNameVisual() const = 0;
    virtual LPCSTR ObjectNameSect() const = 0;
    virtual bool ObjectGetDestroy() const = 0;
    // A motion or somebody's hands lead its body, which does nothing by itself and stays where they have it.
    virtual bool ObjectIsLed() const { return false; }
    // What it runs into loses nothing by it.
    virtual bool ObjectBumpsLightly() const { return false; }
    virtual ICollisionHitCallback* ObjectGetCollisionHitCallback() = 0;
    virtual u16 ObjectID() const = 0;
    virtual IGameObject* IObject() = 0; //--#SM+#--
    virtual ICollisionForm* ObjectCollisionModel() = 0;
    virtual IKinematics* ObjectKinematics() = 0;
    virtual IDamageSource* ObjectCastIDamageSource() = 0;
    virtual void ObjectProcessingDeactivate() = 0;
    virtual void ObjectProcessingActivate() = 0;
    virtual void ObjectSpatialMove() = 0;
    virtual CPhysicsShell*& ObjectPPhysicsShell() = 0;
    virtual void enable_notificate() = 0;
    virtual bool has_parent_object() = 0;
    virtual void on_physics_disable() = 0;
    virtual IPHCapture* PHCapture() = 0;
    virtual bool IsInventoryItem() = 0;
    virtual bool IsActor() = 0;
    virtual bool IsCollideWithBullets() = 0; //--#SM+#--
    // The hands of the player are wanted for what is dragged along.
    virtual void HideAllWeapons(bool hide) = 0;
    // Where the hands of the player hold what he drags, from where he stands, and how far they take it from. False: the bone
    // named for it by the model holds, within the distance named there.
    virtual bool ObjectHands(Fvector& /*at*/, float& /*reach*/) { return false; }
    virtual CPHSoundPlayer* ObjectPhSoundPlayer() = 0;
    virtual ICollisionDamageReceiver* ObjectPhCollisionDamageReceiver() = 0;
    virtual void BonceDamagerCallback(float& damage_factor) = 0;
};

inline IPhysicsShellHolder::~IPhysicsShellHolder() = default;
