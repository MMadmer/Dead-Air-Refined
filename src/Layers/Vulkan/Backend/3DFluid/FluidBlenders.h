#pragma once

namespace xray::render::RENDER_NAMESPACE
{
class CBlender_fluid_advect : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: 3dfluid maths"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

class CBlender_fluid_advect_velocity : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: 3dfluid maths"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

class CBlender_fluid_simulate : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: 3dfluid maths"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

class CBlender_fluid_obst : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: 3dfluid maths 2"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

class CBlender_fluid_emitter : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: 3dfluid emitters"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

class CBlender_fluid_obstdraw : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: 3dfluid maths 2"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

class CBlender_fluid_raydata : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: 3dfluid maths 2"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

//	The campfire's simulation passes and its own ray-cast. Separate blenders because a shader
//	only carries six elements and the stock ray-cast already uses five of them.
class CBlender_fluid_dafire : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: 3dfluid campfire"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

class CBlender_fluid_dafire_ray : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: 3dfluid campfire raycast"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

class CBlender_fluid_raycast : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: 3dfluid maths 2"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};

// One step of the simulation as a compute kernel (PERF_DESIGN.md F2): the pixel shader's
// textures, samplers and constants, bound in element 0 only.
class CBlender_fluid_compute : public IBlender
{
    pcstr m_kernel;

public:
    explicit CBlender_fluid_compute(pcstr kernel) : m_kernel(kernel) {}
    LPCSTR getComment() override { return "INTERNAL: 3dfluid compute step"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override;
};
} // namespace xray::render::RENDER_NAMESPACE
