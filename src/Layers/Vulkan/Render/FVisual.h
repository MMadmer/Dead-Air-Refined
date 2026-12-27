// FVisual.h: interface for the FVisual class.
//
//////////////////////////////////////////////////////////////////////
#pragma once

#include "FBasicVisual.h"

namespace xray::render
{
class Fvisual : public dxRender_Visual, public IRender_Mesh
{
public:
    IRender_Mesh* m_fast;

public:
    void Render(CBackend& cmd_list, float LOD, bool use_fast_geo) override;
    void Load(LPCSTR N, IReader* data, u32 dwFlags) override;
    void Copy(dxRender_Visual* pFrom) override;
    void Release() override;
    bool has_own_vertices() const override { return vStride != 0; }

    Fvisual();
    ~Fvisual() override;
};
} // namespace xray::render
