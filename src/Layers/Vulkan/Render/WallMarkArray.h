#pragma once

#include "Include/xrRender/WallMarkArray.h"

namespace xray::render
{
class CWallMarkArray : public IWallMarkArray
{
public:
    ~CWallMarkArray() override;
    void Copy(IWallMarkArray& _in) override;

    void AppendMark(LPCSTR s_textures) override;
    void clear() override;
    bool empty() override;

    ref_shader* GenerateWallmark();

private:
    using ShaderVec = xr_vector<ref_shader>;

    ShaderVec m_CollideMarks;
};
} // namespace xray::render
