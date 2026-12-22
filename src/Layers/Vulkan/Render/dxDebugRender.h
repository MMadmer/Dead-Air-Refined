#pragma once

#ifdef DEBUG

#include "Include/xrRender/DebugRender.h"

namespace xray::render::RENDER_NAMESPACE
{
class dxDebugRender : public IDebugRender
{
public:
    dxDebugRender();

    void Render() override;
    void add_lines(
        Fvector const* vertices, u32 const& vertex_count, u16 const* pairs, u32 const& pair_count, u32 const& color) override;

    // routed to RCache
    void NextSceneMode() override;
    void ZEnable(bool bEnable) override;
    void OnFrameEnd() override;
    void SetShader(const debug_shader& shader) override;
    void CacheSetXformWorld(const Fmatrix& M) override;
    void CacheSetCullMode(CullMode) override;
    void SetAmbient(u32 colour) override;

    // Shaders
    void SetDebugShader(dbgShaderHandle shdHandle) override;
    void DestroyDebugShader(dbgShaderHandle shdHandle) override;

#ifdef DEBUG
    void dbg_DrawTRI(Fmatrix& T, Fvector& p1, Fvector& p2, Fvector& p3, u32 C) override;
#endif //	DEBUG

    virtual void Register() {}
    virtual void Unregister() {}

private:
    void try_render(u32 const& vertex_count, u32 const& index_count);

private:
    enum
    {
        line_vertex_limit = 32767,
        line_index_limit = 32767
    };

private:
    using Indices = xr_vector<u16>;
    using Vertices = xr_vector<FVF::L>;

protected:
    Vertices m_line_vertices;
    Indices m_line_indices;

private:
    ref_shader m_dbgShaders[dbgShaderCount];
};

extern dxDebugRender DebugRenderImpl;
extern dxDebugRender* rdebug_render;
} // namespace xray::render::RENDER_NAMESPACE
#endif // DEBUG
