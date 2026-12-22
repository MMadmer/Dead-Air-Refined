#pragma once

#include "Include/xrRender/ThunderboltDescRender.h"

namespace xray::render::RENDER_NAMESPACE
{
class IRender_DetailModel;

class dxThunderboltDescRender : public IThunderboltDescRender
{
public:
    void Copy(IThunderboltDescRender& _in) override;

    void CreateModel(LPCSTR m_name) override;
    void DestroyModel() override;
    // private:
public:
    IRender_DetailModel* l_model;
};
} // namespace xray::render::RENDER_NAMESPACE
