// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#pragma hdrstop

#include "blender_da_scene_display.h"

namespace xray::render
{
void CBlender_da_scene_display::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    switch (C.iElement)
    {
    case 0:
        C.r_Pass("da_fullscreen", "da_scene_display", FALSE, FALSE, FALSE);
        C.r_dx11Texture("s_image", r2_RT_generic0);
        C.r_End();
        break;
    case 1:
        C.r_Pass("da_fullscreen", "da_scene_light", FALSE, FALSE, FALSE);
        C.r_dx11Texture("s_image", r2_RT_generic0);
        C.r_End();
        break;
    case 2:
        C.r_Pass("da_fullscreen", "da_scene_display", FALSE, FALSE, FALSE);
        C.r_dx11Texture("s_image", r2_RT_upscaled);
        C.r_End();
        break;
    case 3:
        C.r_Pass("da_fullscreen", "da_scene_display_traced", FALSE, FALSE, FALSE);
        C.r_dx11Texture("s_image", r2_RT_rt_refl);
        C.r_End();
        break;
    }
}
} // namespace xray::render
