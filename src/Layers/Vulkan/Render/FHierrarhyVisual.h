// FHierrarhyVisual.h: interface for the FHierrarhyVisual class.
//
//////////////////////////////////////////////////////////////////////


#pragma once

#include "FBasicVisual.h"

namespace xray::render::RENDER_NAMESPACE
{
class FHierrarhyVisual : public dxRender_Visual
{
public:
    xr_vector<dxRender_Visual*> children;
    BOOL bDontDelete;

public:
    FHierrarhyVisual();
    ~FHierrarhyVisual() override;

    void Load(const char* N, IReader* data, u32 dwFlags) override;
    void Copy(dxRender_Visual* pFrom) override;
    void Release() override;
    IRenderVisual* getSubModel(u8 idx) override //--#SM+#--
    {
        if (children.size() > idx)
            return children[idx];
        return nullptr;
    }
};
} // namespace xray::render::RENDER_NAMESPACE
