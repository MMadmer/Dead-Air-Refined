#pragma once

#include "xrEngine/CameraBase.h"
#include "xrEngine/ObjectRef.h"
#include "xrCore/_quaternion.h"
#include "player/CameraClearance.h"
#include "xrEngine/Feel_Touch.h"

class CCameraLook : public CCameraBase
{
    using inherited = CCameraBase;

    Fvector2 lim_zoom{};
    float dist{};
    float m_away{}; // how far from the point it looks past the camera stands
    CameraClearance m_around;

public:
    CCameraLook(IGameObject* p, u8 flags = 0) : CCameraBase(p, flags) {}

    void Load(pcstr section) override;
    void Move(int cmd, float val = 0, float factor = 1.0f) override;

    void OnActivate(CCameraBase* old_cam) override;
    void Update(const Fvector& point, Fvector& noise_dangle) override;

    float GetWorldYaw() override { return -yaw; }
    float GetWorldPitch() override { return pitch; }

protected:
    // The camera stands `way` off the point, or as near to that as things around let it: it comes closer at once and goes
    // back as smoothly as the player has set. The view has been turned before.
    void StandOff(const Fvector& point, const Fvector& way);
    void UpdateDistance(const Fvector& point);
};

class CCameraLook2 : public CCameraLook
{
public:
    Fvector m_cam_offset{}; // from the point it looks past, turned by the yaw of the view

protected:
    ObjectRef<IGameObject> m_locked_enemy;
    Fvector2 m_autoaim_inertion_yaw{};
    Fvector2 m_autoaim_inertion_pitch{};
    void UpdateAutoAim();

public:
    CCameraLook2(IGameObject* p, u8 flags = 0) : CCameraLook(p, flags) {}

    void Update(const Fvector& point, Fvector& noise_dangle) override;
    void Load(pcstr section) override;
};

class CCameraFixedLook : public CCameraLook
{
    using inherited = CCameraLook;

public:
    CCameraFixedLook(IGameObject* p, u8 flags = 0) : CCameraLook(p, flags) {}

    void Move(int cmd, float val = 0, float factor = 1.0f) override;
    void OnActivate(CCameraBase* old_cam) override;
    void Update(const Fvector& point, Fvector& noise_dangle) override;
    void Set(float Y, float P, float R) override;

private:
    Fquaternion m_final_dir{};
    Fquaternion m_current_dir{};
};
