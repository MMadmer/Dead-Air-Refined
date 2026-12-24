#pragma once

#include "xrEngine/ObjectRef.h"

class CInventory;
class CGameObject;
class CCameraBase;
class CActor;
struct ControlIntent;
enum class EKeyContext;

class CHolderCustom
{
private:
    ObjectRef<CGameObject> m_owner;
    ObjectRef<CActor> m_ownerActor;

protected:
    CGameObject* Owner() { return m_owner; }
    CActor* OwnerActor() { return m_ownerActor; }

protected:
    // The view of the seat turns with whoever looks from it.
    void TurnCamera(const ControlIntent& intent);

protected:
    bool m_bEnterLocked{};
    bool m_bExitLocked{};

public:
    shared_str m_sUseAction;

public:
    CHolderCustom() = default;
    virtual ~CHolderCustom() { ; }
    // The view from the seat, asked for by the one in it once the seat has been updated.
    virtual void UpdateEx(float fov){};
    virtual CHolderCustom* cast_holder_custom() { return this; }
    bool Engaged() { return static_cast<bool>(m_owner); }

    // What the one in the seat wants of it in this frame.
    virtual void Control(const ControlIntent& intent) = 0;
    // The set of actions the player's keys have here beside those of the whole game.
    virtual EKeyContext KeyContext() const;

    // Inventory for the car
    virtual CInventory* GetInventory() = 0;

    virtual void cam_Update(float dt, float fov = 90.0f) = 0;

    bool EnterLocked() const { return m_bEnterLocked; }
    bool ExitLocked() const { return m_bExitLocked; }
    void SetEnterLocked(bool v) { m_bEnterLocked = v; }
    void SetExitLocked(bool v) { m_bExitLocked = v; }
    virtual bool Use(const Fvector& pos, const Fvector& dir, const Fvector& foot_pos) = 0;
    virtual bool attach_Actor(CGameObject* actor);
    virtual void detach_Actor();
    virtual bool allowWeapon() const = 0;
    virtual bool HUDView() const = 0;
    virtual Fvector ExitPosition() = 0;
    virtual Fvector ExitVelocity() { return Fvector().set(0, 0, 0); }
    virtual CCameraBase* Camera() = 0;
    virtual void Action(u16 id, u32 flags){};
    virtual void SetParam(int id, Fvector2 val){};
    virtual void SetParam(int id, Fvector val){};

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};
