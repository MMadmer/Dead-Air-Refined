#pragma once

class IPhysicsShell;
class IPhysicsElement;
class IPhysicsGeometry;

namespace xray::render::RENDER_NAMESPACE
{
class CFluidGrid;
class CFluidData;

class CFluidObstacles
{
public:
    CFluidObstacles(int gridWidth, int gridHeight, int gridDepth, CFluidGrid* pGrid);
    ~CFluidObstacles();

    void ProcessObstacles(const CFluidData& FluidData, float timestep);

private:
    enum ObstacleShader
    {
        OS_OOBB = 0,
        OS_DynamicOOBB,
        OS_NumShaders
    };

private:
    void InitShaders();
    void DestroyShaders();

    void ProcessStaticObstacles(const CFluidData& FluidData, const Fmatrix& WorldToFluid);
    void ProcessDynamicObstacles(const CFluidData& FluidData, const Fmatrix& WorldToFluid, float timestep);

    //	This technique renders several objects.
    void RenderPhysicsShell(const IPhysicsShell* pShell, const Fmatrix& WorldToFluid, float timestep);
    void RenderPhysicsElement(const IPhysicsElement& Element, const Fmatrix& WorldToFluid, float timestep);

    void RenderStaticOOBB(const Fmatrix& Transform);
    // void	RenderDynamicOOBB( const IPhysicsElement &Element, const Fmatrix &WorldToFluid, float timestep);
    void RenderDynamicOOBB(const IPhysicsGeometry& Geometry, const Fmatrix& WorldToFluid, float timestep);

private:
    Fvector3 m_vGridDim;

    ref_selement m_ObstacleTechnique[OS_NumShaders];

    CFluidGrid* m_pGrid;

    //	Cache vectors to avoid memory reallocations
    //	TODO: DX11: Reserve memory on object creation
    xr_vector<ISpatial*> m_lstRenderables;
    xr_vector<const IPhysicsShell*> m_lstShells;
    xr_vector<const IPhysicsElement*> m_lstElements;
};
} // namespace xray::render::RENDER_NAMESPACE
