// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// Script-owned camera for scenes that drive the view for a while (the ledge climb).
//
// The other effects ADD a correction to what the actor's camera has computed (recoil, the walk bob,
// a hit). A climb needs the opposite: the camera has to sit exactly where the script puts it, and
// no bob may leak in. AbsolutePositioning() says so: the effect owns the view (CameraRig).
//
// The view goes after the target along one curve at any frame rate, and turns the short way round.
//
// Scheme after the Monolith engine's CFPCamEffector (demonized); rewritten for CEffectorCam.

#include "xrEngine/Effector.h"
#include "xrEngine/Feel_Touch.h"

class CDaScriptCamEffector final : public CEffectorCam
{
public:
    CDaScriptCamEffector();

    // The target the script writes every frame: position and heading/pitch/bank.
    Fvector m_position;
    Fvector m_hpb;

    // 0 = default smoothing, 1 = snap to the target, larger = softer.
    u32 m_smoothing;

    // Whether the hands are drawn over the owned camera.
    bool m_hud_enabled;

    // Lives until removed explicitly: a climb has no known duration up front.
    bool Valid() override { return true; }
    bool AbsolutePositioning() override { return true; }
    bool ProcessCam(CameraPose& view) override;

private:
    CameraPose m_view; // on its way to the target
    bool m_started{};
};
