// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "da_temporal.h"

#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"

namespace xray::render
{
// What is held in the hands is seen through the projection of the hands. Lives as long as the draw.
class HandsView
{
    CBackend& m_cmd;
    const Fmatrix m_project;
    const bool m_on;

    static void set_texgen(CBackend& cmd_list, const Fmatrix& to_clip)
    {
        const Fmatrix to_texture =
        {
            {0.5f, 0.0f, 0.0f}, 0.0f,
            {0.0f, -0.5f, 0.0f}, 0.0f,
            {0.0f, 0.0f, 1.0f}, 0.0f,
            {0.5f, 0.5f, 0.0f}, 1.0f
        };
        Fmatrix both;
        both.mul(to_texture, to_clip);
        cmd_list.set_c("mVPTexgen", both);
    }

public:
    static float fov() { return psHUD_FOV * Device.fFOV; }

    HandsView(CBackend& cmd_list, const bool on) : m_cmd(cmd_list), m_project(cmd_list.xforms.m_p), m_on(on)
    {
        if (!on)
            return;
        Fmatrix project, full;
        project.build_projection(deg2rad(fov()), Device.fASPECT, HUD_VIEWPORT_NEAR, env::frame().weather.far_plane);
        // Jittered like the rest of the scene the temporal pass resolves.
        project = da_jitter_project(project);
        full.mul(project, cmd_list.xforms.m_v);
        cmd_list.set_xform_project(project);
        RImplementation.rmNear(cmd_list);
        set_texgen(cmd_list, full);
    }
    ~HandsView()
    {
        if (!m_on)
            return;
        RImplementation.rmNormal(m_cmd);
        m_cmd.set_xform_project(m_project);
        set_texgen(m_cmd, m_cmd.xforms.m_vp);
    }
    HandsView(const HandsView&) = delete;
    HandsView& operator=(const HandsView&) = delete;
};
} // namespace xray::render
