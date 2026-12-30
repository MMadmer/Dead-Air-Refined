#include "stdafx.h"
#include "RenderFactory.h"

#include "StatGraphRender.h"
#include "LensFlareRender.h"
#include "ImGuiRender.h"
#include "ThunderboltRender.h"
#include "EnvironmentRender.h"

#include "WallMarkArray.h"
#include "UISequenceVideoItemRender.h"
#include "UIShader.h"

namespace xray::render
{
CRenderFactory RenderFactoryImpl;

#define RENDER_FACTORY_IMPLEMENT(Class, Impl)\
    I##Class* CRenderFactory::Create##Class()\
    { return xr_new<Impl>(); }\
    void CRenderFactory::Destroy##Class(I##Class* pObject)\
    { xr_delete((Impl*&)pObject); }

RENDER_FACTORY_IMPLEMENT(UISequenceVideoItem, CUISequenceVideoItemRender)
RENDER_FACTORY_IMPLEMENT(UIShader, CUIShader)
RENDER_FACTORY_IMPLEMENT(StatGraphRender, CStatGraphRender)
RENDER_FACTORY_IMPLEMENT(WallMarkArray, CWallMarkArray)

RENDER_FACTORY_IMPLEMENT(ThunderboltRender, CThunderboltRender)
RENDER_FACTORY_IMPLEMENT(LensFlareRender, CLensFlareRender)
RENDER_FACTORY_IMPLEMENT(ImGuiRender, CImGuiRender)
RENDER_FACTORY_IMPLEMENT(EnvironmentRender, CEnvironmentRender)
RENDER_FACTORY_IMPLEMENT(FlareRender, CFlareRender)
} // namespace xray::render
