#pragma once

#include "xrCore/xr_resource.h"
#include "tss_def.h"

#include "State.h"

namespace xray::render
{
#pragma pack(push, 4)
//////////////////////////////////////////////////////////////////////////
// Atomic resources
//////////////////////////////////////////////////////////////////////////
struct SInputSignature : public xr_resource_flagged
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
using ref_input_sign = resptr_core<SInputSignature, resptr_base<SInputSignature>>;
//////////////////////////////////////////////////////////////////////////
struct xr_resource_shader : public xr_resource_named
{
    u32 settings{}; // those of CRender::shader_options its sources read, a bit each
};

struct SVS : public xr_resource_shader
{
    gvk::VertexShader* sh;
    R_constant_table constants;
    shared_str source; // name given to CreateShader, before the skinning suffix
    ref_input_sign signature;
    SVS();
    ~SVS();
};
using ref_vs = resptr_core<SVS, resptr_base<SVS>>;

//////////////////////////////////////////////////////////////////////////
struct SPS : public xr_resource_shader
{
    gvk::PixelShader* sh;
    R_constant_table constants;
    shared_str source; // name given to CreateShader, before the skinning suffix
    bool states_light = true; // made for the scene's light, not for a display's colours (gvk_shader_display.h)
    ~SPS();
};
using ref_ps = resptr_core<SPS, resptr_base<SPS>>;

//////////////////////////////////////////////////////////////////////////
struct SGS : public xr_resource_shader
{
    gvk::GeometryShader* sh;
    R_constant_table constants;
    shared_str source; // name given to CreateShader, before the skinning suffix
    ~SGS();
};
using ref_gs = resptr_core<SGS, resptr_base<SGS>>;

struct SHS : public xr_resource_shader
{
	gvk::HullShader* sh;
    R_constant_table constants;
    shared_str source; // name given to CreateShader, before the skinning suffix
    ~SHS();
};
using ref_hs = resptr_core<SHS, resptr_base<SHS>>;

struct SDS : public xr_resource_shader
{
    gvk::DomainShader* sh;
    R_constant_table constants;
    shared_str source; // name given to CreateShader, before the skinning suffix
    ~SDS();
};
using ref_ds = resptr_core<SDS, resptr_base<SDS>>;

struct SCS : public xr_resource_shader
{
    gvk::ComputeShader* sh;
    R_constant_table constants;
    shared_str source; // name given to CreateShader, before the skinning suffix
    ~SCS();
};
using ref_cs = resptr_core<SCS, resptr_base<SCS>>;


//////////////////////////////////////////////////////////////////////////
struct SState : public xr_resource_flagged
{
    CRenderState* state;
    SimulatorStates state_code;
    SState() = default;
    ~SState();
};
using ref_state = resptr_core<SState, resptr_base<SState>>;

//////////////////////////////////////////////////////////////////////////
struct SDeclaration : public xr_resource_flagged
{
    //	Maps input signature to input layout
    // One cache per draw context: a shared tree is rebuilt on insert while other worker
    // backends may be walking it, so the first decl+shader pair after a level load could
    // crash a worker thread. Same split as pZRT.
    xr_map<const xr_vector<u8>*, gvk::InputLayout*> vs_to_layout[R__NUM_CONTEXTS];
    xr_vector<gvk::InputElementDesc> input_elements;

    //	The legacy declaration, kept for comparison only
    xr_vector<VertexElement> dcl_code;
    SDeclaration() = default;
    ~SDeclaration();
};
using ref_declaration = resptr_core<SDeclaration, resptr_base<SDeclaration>>;

#pragma pack(pop)
} // namespace xray::render
