#include "stdafx.h"
#pragma hdrstop

#include "blender_postprocess.h"

namespace xray::render
{
CBlender_postprocess_msaa::CBlender_postprocess_msaa() { description.CLS = 0; }
CBlender_postprocess_msaa::~CBlender_postprocess_msaa() {}
void CBlender_postprocess_msaa::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    switch (C.iElement)
    {
    case 0:
        C.r_Pass("stub_notransform_postpr", "postprocess", FALSE, FALSE, FALSE, FALSE, gvk::LEGACY_BLEND_SRCALPHA,
            gvk::LEGACY_BLEND_INVSRCALPHA);
        C.r_dx11Texture("s_base0", r2_RT_generic);
        C.r_dx11Texture("s_base1", r2_RT_generic);
        C.r_dx11Texture("s_noise", "fx" DELIMITER "fx_noise2");

        C.r_dx11Sampler("smp_rtlinear");
        C.r_dx11Sampler("smp_linear");
        C.r_End();
        break;

    case 4: // use color map
        C.r_Pass("stub_notransform_postpr", "postprocess_CM", FALSE, FALSE, FALSE, FALSE, gvk::LEGACY_BLEND_SRCALPHA,
            gvk::LEGACY_BLEND_INVSRCALPHA);
        C.r_dx11Texture("s_base0", r2_RT_generic);
        C.r_dx11Texture("s_base1", r2_RT_generic);
        C.r_dx11Texture("s_noise", "fx" DELIMITER "fx_noise2");
        C.r_dx11Texture("s_grad0", "$user$cmap0");
        C.r_dx11Texture("s_grad1", "$user$cmap1");

        C.r_dx11Sampler("smp_rtlinear");
        C.r_dx11Sampler("smp_linear");
        C.r_End();
        break;
    }
}
} // namespace xray::render
