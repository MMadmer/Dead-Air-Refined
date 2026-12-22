#pragma once

#include "Include/xrRender/StatGraphRender.h"
#include "xrEngine/StatGraph.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxStatGraphRender : public IStatGraphRender
{
public:
    void Copy(IStatGraphRender& _in) override;

    void OnDeviceCreate() override;
    void OnDeviceDestroy() override;
    void OnRender(CStatGraph& owner) override;

private:
    void RenderBack(CStatGraph& owner);
    static void RenderBars(CStatGraph& owner, FVF::L** ppv, CStatGraph::ElementsDeq& pelements);
    void RenderBarLines(CStatGraph& owner, FVF::L** ppv, CStatGraph::ElementsDeq& pelements) const;
    void RenderLines(CStatGraph& owner, FVF::L** ppv, CStatGraph::ElementsDeq& pelements) const;
    static void RenderMarkers(CStatGraph& owner, FVF::L** ppv, CStatGraph::MarkersDeq& pmarkers);

private:
    ref_geom hGeomTri;
    ref_geom hGeomLine;
};
} // namespace xray::render::RENDER_NAMESPACE
