#pragma once

#include "xrCore/xr_resource.h"
#include "tss_def.h"

#include "Layers/Vulkan/Backend/StateManager/dx11State.h"

namespace xray::render::RENDER_NAMESPACE
{
#pragma pack(push, 4)
//////////////////////////////////////////////////////////////////////////
// Atomic resources
//////////////////////////////////////////////////////////////////////////
struct ECORE_API SInputSignature : public xr_resource_flagged
{
    // The vertex shader's container v2: its reflection names the inputs the shader reads (CreateInputLayout).
    xr_vector<u8> signature;
    // What makes two signatures one: the inputs (semantic, index, location, size, type, system value).
    xr_vector<u8> key;
    // The vertex shader consumes POSITION (plus system values) and nothing else, so the
    // level's position-only fast geometry can feed it. Anything that also reads texture
    // coordinates (alpha-tested shadow casters) needs the full vertex format: the layout
    // for the stripped one cannot even be created.
    bool position_only{ false };
    SInputSignature(const void* container, size_t size, xr_vector<u8>&& inputs);
    ~SInputSignature();
};
typedef resptr_core<SInputSignature, resptr_base<SInputSignature>> ref_input_sign;
//////////////////////////////////////////////////////////////////////////
struct ECORE_API SVS : public xr_resource_named
{
    gvk::VertexShader* sh;
    R_constant_table constants;
    bool dxil{}; // DXC output (R5 in DXC mode); a graphics pipeline never mixes formats
    shared_str source; // name given to CreateShader, before the skinning/MSAA-sample suffix
    ref_input_sign signature;
    SVS();
    ~SVS();
};
typedef resptr_core<SVS, resptr_base<SVS>> ref_vs;

//////////////////////////////////////////////////////////////////////////
struct ECORE_API SPS : public xr_resource_named
{
    gvk::PixelShader* sh;
    R_constant_table constants;
    bool dxil{}; // DXC output (R5 in DXC mode); a graphics pipeline never mixes formats
    shared_str source; // name given to CreateShader, before the skinning/MSAA-sample suffix
    ~SPS();
};
typedef resptr_core<SPS, resptr_base<SPS>> ref_ps;

//////////////////////////////////////////////////////////////////////////
struct ECORE_API SGS : public xr_resource_named
{
    gvk::GeometryShader* sh;
    R_constant_table constants;
    bool dxil{}; // DXC output (R5 in DXC mode); a graphics pipeline never mixes formats
    shared_str source; // name given to CreateShader, before the skinning/MSAA-sample suffix
    ~SGS();
};
typedef resptr_core<SGS, resptr_base<SGS>> ref_gs;

struct ECORE_API SHS : public xr_resource_named
{
	gvk::HullShader* sh;
    R_constant_table constants;
    bool dxil{}; // DXC output (R5 in DXC mode); a graphics pipeline never mixes formats
    shared_str source; // name given to CreateShader, before the skinning/MSAA-sample suffix
    ~SHS();
};
typedef resptr_core<SHS, resptr_base<SHS>> ref_hs;

struct ECORE_API SDS : public xr_resource_named
{
    gvk::DomainShader* sh;
    R_constant_table constants;
    bool dxil{}; // DXC output (R5 in DXC mode); a graphics pipeline never mixes formats
    shared_str source; // name given to CreateShader, before the skinning/MSAA-sample suffix
    ~SDS();
};
typedef resptr_core<SDS, resptr_base<SDS>> ref_ds;

struct ECORE_API SCS : public xr_resource_named
{
    gvk::ComputeShader* sh;
    R_constant_table constants;
    bool dxil{}; // DXC output (R5 in DXC mode); a graphics pipeline never mixes formats
    shared_str source; // name given to CreateShader, before the skinning/MSAA-sample suffix
    ~SCS();
};
typedef resptr_core<SCS, resptr_base<SCS>> ref_cs;


//////////////////////////////////////////////////////////////////////////
struct ECORE_API SState : public xr_resource_flagged
{
    dx11State* state;
    SimulatorStates state_code;
    SState() = default;
    ~SState();
};
typedef resptr_core<SState, resptr_base<SState>> ref_state;

//////////////////////////////////////////////////////////////////////////
struct ECORE_API SDeclaration : public xr_resource_flagged
{
    //	Maps input signature to input layout
    // One cache per draw context: a shared tree is rebuilt on insert while other worker
    // backends may be walking it, so the first decl+shader pair after a level load could
    // crash a worker thread. Same split as v_constant_buffer and pZRT.
    xr_map<const xr_vector<u8>*, gvk::InputLayout*> vs_to_layout[R__NUM_CONTEXTS];
    xr_vector<gvk::InputElementDesc> dx11_dcl_code;

    //	Use this for DirectX10 to cache DX9 declaration for comparison purpose only
    xr_vector<VertexElement> dcl_code;
    SDeclaration() = default;
    ~SDeclaration();
};
typedef resptr_core<SDeclaration, resptr_base<SDeclaration>> ref_declaration;

#pragma pack(pop)
} // namespace xray::render::RENDER_NAMESPACE
