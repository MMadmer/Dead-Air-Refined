#include "stdafx.h"
#pragma hdrstop

#include "blender_light_occq.h"

namespace xray::render::RENDER_NAMESPACE
{
CBlender_light_occq::CBlender_light_occq() { description.CLS = 0; }
CBlender_light_occq::~CBlender_light_occq() {}
void CBlender_light_occq::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    switch (C.iElement)
    {
    case 0: // occlusion testing
        C.r_Pass("dumb", "dumb", false, TRUE, FALSE, FALSE);
        C.r_End();
        // Color write as well as culling and stencil are set up manually in code.
        break;
    case 1: // NV40 optimization :)
        C.r_Pass("stub_notransform_t", "dumb", false, FALSE, FALSE, FALSE);
        C.r_ColorWriteEnable(false, false, false, false);
        C.r_CullMode(gvk::LEGACY_CULL_NONE);
        C.r_Stencil(TRUE, gvk::CMP_LESSEQUAL, 0xff, 0x00); // keep/keep/keep
        C.r_End();
        break;
    case 2: // Stencil clear in case we've ran out of markers.
        C.r_Pass("stub_notransform_t", "dumb", false, FALSE, FALSE, FALSE);
        C.r_ColorWriteEnable(false, false, false, false);
        C.r_CullMode(gvk::LEGACY_CULL_NONE);
        if (RImplementation.o.msaa)
            C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0x00, 0x7E, gvk::LEGACY_STENCILOP_ZERO, gvk::LEGACY_STENCILOP_ZERO, gvk::LEGACY_STENCILOP_ZERO);
        else
        {
            // Clear all bits except the last one
            C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0x00, 0xFE, gvk::LEGACY_STENCILOP_ZERO, gvk::LEGACY_STENCILOP_ZERO, gvk::LEGACY_STENCILOP_ZERO);
        }
        // C.r_Stencil(TRUE,gvk::CMP_ALWAYS,0x00,0xFF, gvk::LEGACY_STENCILOP_ZERO, gvk::LEGACY_STENCILOP_ZERO, gvk::LEGACY_STENCILOP_ZERO);
        // keep/keep/keep
        C.r_End();
        break;
    }
}
} // namespace xray::render::RENDER_NAMESPACE
