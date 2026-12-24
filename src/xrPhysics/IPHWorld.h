#pragma once

#include "xrCDB/xrCDB.h" // build_callback
#include "PhysicsExternalCommon.h"

class CObjectSpace;
class CGameMtlLibrary;
class CPhysicsShell;
class CPHCondition;
class CPHAction;
class IGameObject;
class IPhysicsShellHolder;

// The objects of the game as the physics asks for them.
class XR_NOVTABLE IPhysicsObjects
{
public:
    virtual IGameObject* Find(u16 id) = 0;
    virtual IPhysicsShellHolder* Holder(IGameObject& object) = 0; // none for one that has no body

protected:
    ~IPhysicsObjects() = default;
};

class IPHWorld
{
public:
    virtual ~IPHWorld() {}
    virtual float Gravity() = 0;
    virtual void SetGravity(float g) = 0;
    // The triangles of the level in the box are others now, or their materials are: what lies there moves again.
    virtual void level_changed(const Fbox& where) = 0;
    virtual bool Processing() = 0;
    // Since the world was made.
    virtual u64 StepsNum() const = 0;
    // Advances the world by a frame of the game: as many steps as its time holds.
    virtual void FrameStep(float seconds) = 0;
    // The world's part of a frame of the game.
    virtual void OnFrame() = 0;
    virtual void SetStep(float s) = 0;
    virtual void set_default_contact_shotmark(ContactCallbackFun* f) = 0;
    virtual void set_default_character_contact_shotmark(ContactCallbackFun* f) = 0;
    virtual void AddCall(CPHCondition* c, CPHAction* a) = 0;
    virtual void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) = 0;
#ifdef DEBUG
    virtual u16 ObjectsNumber() = 0;
    virtual u16 UpdateObjectsNumber() = 0;
    virtual void OnRender() = 0;
#endif
};

IPHWorld* physics_world();
void create_physics_world(CObjectSpace* os, IPhysicsObjects* objects);
void destroy_physics_world();
void destroy_object_space(CObjectSpace*& os);
