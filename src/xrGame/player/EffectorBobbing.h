#ifndef _EFFECTOR_BOBBING_H
#define _EFFECTOR_BOBBING_H
#pragma once

#include "item/CameraEffector.h"
#include "xrEngine/camera/CameraRig.h"

class CEffectorBobbing : public CEffectorCam
{
    float fTime;

    u32 dwMState;
    float fReminderFactor;
    bool is_limping;
    bool m_bZoomMode;

    float m_fAmplitudeRun;
    float m_fAmplitudeWalk;
    float m_fAmplitudeLimp;

    float m_fSpeedRun;
    float m_fSpeedWalk;
    float m_fSpeedLimp;

    // The step phase runs on at the current pace, so a change of pace (walk, run, crouch) goes on
    // from where the step was; the amplitude follows the pace's own over amplitude_smooth_time.
    float m_phase{};
    float m_amplitude{};
    float m_amplitude_smooth_time{};

public:
    CEffectorBobbing();
    ~CEffectorBobbing() override;
    bool ProcessCam(CameraPose& view) override;
    float Strength() const override { return g_accessibility.head_bob; }
    void SetState(u32 st, bool limping, bool ZoomMode);

    // The step the camera is in: a stride is 2 PI, a foot lands at 0 and at PI; the amplitude is 0 at a standstill.
    float StepPhase() const { return m_phase; }
    float StepAmplitude() const { return m_amplitude * fReminderFactor; }
};

#endif //_EFFECTOR_BOBBING_H
