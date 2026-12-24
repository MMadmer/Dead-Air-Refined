#include "stdafx.h"
#pragma hdrstop

#include "blender_light_marker.h"

namespace xray::render
{
CBlender_light_marker::CBlender_light_marker() { description.CLS = 0; }
CBlender_light_marker::~CBlender_light_marker() {}
void CBlender_light_marker::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);

    if (C.iElement)
        return;
    // All bits but the last one, once the markers have run out.
    const u32 mask = RImplementation.o.msaa ? 0x7E : 0xFE;
    C.r_Pass("stub_notransform_t", "dumb", false, FALSE, FALSE, FALSE);
    C.r_ColorWriteEnable(false, false, false, false);
    C.r_CullMode(gvk::LEGACY_CULL_NONE);
    C.r_Stencil(TRUE, gvk::CMP_ALWAYS, 0x00, mask, gvk::LEGACY_STENCILOP_ZERO, gvk::LEGACY_STENCILOP_ZERO, gvk::LEGACY_STENCILOP_ZERO);
    C.r_End();
}
} // namespace xray::render
