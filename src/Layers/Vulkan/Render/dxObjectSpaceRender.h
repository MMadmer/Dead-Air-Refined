#pragma once

#ifdef DEBUG
#include "Include/xrRender/ObjectSpaceRender.h"
#include "xrEngine/xr_collide_form.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxObjectSpaceRender : public IObjectSpaceRender
{
public:
    dxObjectSpaceRender();
    ~dxObjectSpaceRender() override;
    void Copy(IObjectSpaceRender& _in) override;

    void dbgRender() override;
    void dbgAddSphere(const Fsphere& sphere, u32 colour) override;
    void dbgReserveSphere(size_t count) override;
    void SetShader() override;

private:
    ref_shader m_shDebug;
    clQueryCollision q_debug; // MT: dangerous
    xr_vector<std::pair<Fsphere, u32>> dbg_S; // MT: dangerous
};

} // namespace xray::render::RENDER_NAMESPACE
#endif // DEBUG
