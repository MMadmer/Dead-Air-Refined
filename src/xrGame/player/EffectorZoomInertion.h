#pragma once

#include "xrEngine/camera/CameraRig.h"

class CEffectorZoomInertion : public CEffectorCam
{
    //коэффициент скорости "покачивания" прицела
    float m_fFloatSpeed;
    float m_fDispRadius;

    float m_fEpsilon;
    Fvector m_vCurrentPoint;
    Fvector m_vLastPoint;
    Fvector m_vTargetPoint;
    Fvector m_vTargetVel;

    Fvector m_vOldCameraDir;

    u32 m_dwTimePassed;

    //параметры настройки эффектора
    float m_fCameraMoveEpsilon;
    float m_fDispMin;
    float m_fSpeedMin;
    float m_fZoomAimingDispK;
    float m_fZoomAimingSpeedK;
    //время через которое эффектор меняет направление движения
    u32 m_dwDeltaTime;

    LegacyRandom m_Random;

    void CalcNextPoint();
    void LoadParams(LPCSTR Section, LPCSTR Prefix);

public:
    CEffectorZoomInertion();
    ~CEffectorZoomInertion() override;

    void Load();
    void SetParams(float disp);

    bool ProcessCam(CameraPose& view) override;
    float Strength() const override { return g_accessibility.aim_sway; }
    virtual void SetRndSeed(s32 Seed) { m_Random.seed(Seed); };
    // By the word of what is held to the eye, where it says anything.
    void Init(const shared_str& section);

    virtual CEffectorZoomInertion* cast_effector_zoom_inertion() { return this; }
};
