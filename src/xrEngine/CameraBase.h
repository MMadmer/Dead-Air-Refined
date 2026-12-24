// CameraBase.h: interface for the CCameraBase class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "CameraDefs.h"
#include "camera/CameraPose.h"

// refs
class IGameObject;

// XXX: refactor:
// 1. tag and style are used for the same purpose,
// 2. Convert remaining bools to flags
class CCameraBase
{
protected:
    IGameObject* parent;

public:
    enum : u8
    {
        flRelativeLink   = 1 << 0,
        flPositionRigid  = 1 << 1,
        flDirectionRigid = 1 << 2,
    };
    Flags8 m_Flags;

    u8 tag{};
    bool bClampYaw   : 1 {};
    bool bClampPitch : 1 {};

    // Told in the frame the camera is linked to: the parent's with flRelativeLink, else the world's.
    float yaw{}, pitch{}, roll{};

    Fvector2 lim_yaw{}, lim_pitch{};
    Fvector rot_speed{};

    // What it sees, made of the angles in Update(); the owner sets the lens.
    CameraPose pose;

public:
    CCameraBase(IGameObject* p, u8 flags)
        : parent(p), m_Flags{ flags }
    {
        VERIFY(p);
    }

    virtual ~CCameraBase() = 0;

    virtual void Load(pcstr section);

    virtual void OnActivate(CCameraBase* old_cam) { ; }
    virtual void OnDeactivate() { ; }
    virtual void Move(int cmd, float val = 0, float factor = 1.0f) {}
    virtual void Update(const Fvector& point, Fvector& noise_angle) {}
    virtual void Get(Fvector& P, Fvector& D, Fvector& N)
    {
        const Fmatrix view = pose.matrix();
        P.set(view.c);
        D.set(view.k);
        N.set(view.j);
    }
    virtual void Set(float Y, float P, float R)
    {
        yaw = Y;
        pitch = P;
        roll = R;
    }

    virtual float GetWorldYaw() { return 0; }
    virtual float GetWorldPitch() { return 0; }

protected:
    // The view turns this way in the frame the camera is linked to, whose up is the view's vertical.
    void TakeTurn(const Fmatrix& turn);
};

inline CCameraBase::~CCameraBase() = default;
