// FHierrarhyVisual.h: interface for the FHierrarhyVisual class.
//
//////////////////////////////////////////////////////////////////////


#pragma once

#include "FBasicVisual.h"

namespace xray::render
{
class FHierrarhyVisual : public CRenderVisual
{
public:
    xr_vector<CRenderVisual*> children;
    BOOL bDontDelete;

public:
    FHierrarhyVisual();
    ~FHierrarhyVisual() override;

    void Load(const char* N, IReader* data, u32 dwFlags) override;
    void Copy(CRenderVisual* pFrom) override;
    void Release() override;
    IRenderVisual* getSubModel(u8 idx) override //--#SM+#--
    {
        if (children.size() > idx)
            return children[idx];
        return nullptr;
    }
};
} // namespace xray::render
