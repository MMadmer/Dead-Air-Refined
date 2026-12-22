#pragma once

#include "Include/xrRender/WallMarkArray.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxWallMarkArray : public IWallMarkArray
{
public:
    ~dxWallMarkArray() override;
    void Copy(IWallMarkArray& _in) override;

    void AppendMark(LPCSTR s_textures) override;
    void clear() override;
    bool empty() override;
    wm_shader GenerateWallmark() override;

    ref_shader* dxGenerateWallmark();

private:
    using ShaderVec = xr_vector<ref_shader>;

    ShaderVec m_CollideMarks;
};
} // namespace xray::render::RENDER_NAMESPACE
