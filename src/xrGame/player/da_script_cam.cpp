// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "object/da_script_cam.h"

#include "Common/math/Damp.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\script_camera.ltx
struct ScriptCameraData
{
    u32 turn_over, way_over;

    void Read(const Tuning::Section& in)
    {
        in(turn_over, "turn_over", 1);
        in(way_over, "way_over", 1);
    }
};
const Tuning::Table<ScriptCameraData> g_script_camera{"engine_script_camera"};
} // namespace

CDaScriptCamEffector::CDaScriptCamEffector() : CEffectorCam(cefScriptOverride, 0.f)
{
    m_hpb.set(0.f, 0.f, 0.f);
    m_position.set(0.f, 0.f, 0.f);
    m_smoothing = 0;
    m_hud_enabled = false;
}

// What is left of the way after a frame: a moving average over `steps`, as it goes at 60 frames a second.
static float way_left(u32 steps)
{
    const float share = 2.f / float(steps + 1) * (1000.f / 60.f) / float(steps);
    return Damp::left_of_share(1.f - share, Device.fTimeDelta);
}

bool CDaScriptCamEffector::ProcessCam(CameraPose& view)
{
    Fmatrix frame;
    frame.setHPB(m_hpb.x, m_hpb.y, m_hpb.z);
    frame.translate_over(m_position);
    CameraPose target = m_view;
    target.place(frame);

    // One step: the script integrates its own path, smoothing on top would read as lag.
    if (m_smoothing == 1 || !m_started)
        m_view = target;
    else
    {
        const float turn_left = way_left(m_smoothing ? m_smoothing : g_script_camera->turn_over);
        const float way = way_left(m_smoothing ? m_smoothing : g_script_camera->way_over);
        const Fvector position = target.position + (m_view.position - target.position) * way;
        m_view.approach(target, 1.f - turn_left);
        m_view.position = position;
    }
    m_started = true;

    view.position = m_view.position;
    view.rotation = m_view.rotation;
    return true;
}
