// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Enumerations, flags, structures and constants of the interface.
// Written by tools/vulkan_native/gen_gvk.py from names.json; values and layouts are the Windows SDK's.
#pragma once

#include "gvk_format.h"

#include <windows.h>

namespace gvk
{
enum AlphaMode
{
};

enum AsyncGetdataFlag
{
    ASYNC_GETDATA_DONOTFLUSH = 0x1,
};

enum BindFlag
{
    BIND_VERTEX_BUFFER = 0x1L,
    BIND_INDEX_BUFFER = 0x2L,
    BIND_CONSTANT_BUFFER = 0x4L,
    BIND_SHADER_RESOURCE = 0x8L,
    BIND_STREAM_OUTPUT = 0x10L,
    BIND_RENDER_TARGET = 0x20L,
    BIND_DEPTH_STENCIL = 0x40L,
    BIND_UNORDERED_ACCESS = 0x80L,
};

enum Blend
{
    BLEND_ZERO = 1,
    BLEND_ONE = 2,
    BLEND_SRC_COLOR = 3,
    BLEND_INV_SRC_COLOR = 4,
    BLEND_SRC_ALPHA = 5,
    BLEND_INV_SRC_ALPHA = 6,
    BLEND_DEST_ALPHA = 7,
    BLEND_INV_DEST_ALPHA = 8,
    BLEND_DEST_COLOR = 9,
    BLEND_INV_DEST_COLOR = 10,
    BLEND_SRC_ALPHA_SAT = 11,
    BLEND_BLEND_FACTOR = 14,
    BLEND_INV_BLEND_FACTOR = 15,
    BLEND_SRC1_COLOR = 16,
    BLEND_INV_SRC1_COLOR = 17,
    BLEND_SRC1_ALPHA = 18,
    BLEND_INV_SRC1_ALPHA = 19,
};

enum BlendOp
{
    BLEND_OP_ADD = 1,
    BLEND_OP_SUBTRACT = 2,
    BLEND_OP_REV_SUBTRACT = 3,
    BLEND_OP_MIN = 4,
    BLEND_OP_MAX = 5,
};

enum BufferUavFlag
{
    BUFFER_UAV_FLAG_RAW = 0x1,
    BUFFER_UAV_FLAG_APPEND = 0x2,
    BUFFER_UAV_FLAG_COUNTER = 0x4,
};

enum BufferexSrvFlag
{
    BUFFEREX_SRV_FLAG_RAW = 0x1,
};

enum ClearFlag
{
    CLEAR_DEPTH = 0x1L,
    CLEAR_STENCIL = 0x2L,
};

enum CmpFunc
{
    CMP_NEVER = 1,
    CMP_LESS = 2,
    CMP_EQUAL = 3,
    CMP_LESSEQUAL = 4,
    CMP_GREATER = 5,
    CMP_NOTEQUAL = 6,
    CMP_GREATEREQUAL = 7,
    CMP_ALWAYS = 8,
};

enum ColorWriteEnable
{
    COLOR_WRITE_ENABLE_ALL = 15,
};

enum ComparisonFunc
{
    COMPARISON_NEVER = 1,
    COMPARISON_LESS = 2,
    COMPARISON_EQUAL = 3,
    COMPARISON_LESS_EQUAL = 4,
    COMPARISON_GREATER = 5,
    COMPARISON_NOT_EQUAL = 6,
    COMPARISON_GREATER_EQUAL = 7,
    COMPARISON_ALWAYS = 8,
};

enum CounterKind
{
};

enum CounterType
{
};

enum CpuAccessFlag
{
    CPU_ACCESS_WRITE = 0x10000L,
    CPU_ACCESS_READ = 0x20000L,
};

enum CreateDeviceFlag
{
    CREATE_DEVICE_DEBUG = 0x2,
};

enum CubemapFaces
{
};

enum CullMode
{
    CULL_NONE = 1,
    CULL_FRONT = 2,
    CULL_BACK = 3,
};

enum DepthWriteMask
{
    DEPTH_WRITE_MASK_ZERO = 0,
    DEPTH_WRITE_MASK_ALL = 1,
};

enum DeviceContextType
{
    DEVICE_CONTEXT_IMMEDIATE = 0,
    DEVICE_CONTEXT_DEFERRED = 1,
};

enum Devtype
{
};

enum DriverType
{
    DRIVER_TYPE_HARDWARE = 1,
    DRIVER_TYPE_REFERENCE = 2,
};

enum DsvDimension
{
    DSV_DIMENSION_UNKNOWN = 0,
    DSV_DIMENSION_TEXTURE1D = 1,
    DSV_DIMENSION_TEXTURE1DARRAY = 2,
    DSV_DIMENSION_TEXTURE2D = 3,
    DSV_DIMENSION_TEXTURE2DARRAY = 4,
    DSV_DIMENSION_TEXTURE2DMS = 5,
    DSV_DIMENSION_TEXTURE2DMSARRAY = 6,
};

enum DsvFlag
{
    DSV_READ_ONLY_DEPTH = 0x1L,
    DSV_READ_ONLY_STENCIL = 0x2L,
};

enum Feature
{
    FEATURE_THREADING = 0,
    FEATURE_DOUBLES = 1,
    FEATURE_FORMAT_SUPPORT = 2,
    FEATURE_FORMAT_SUPPORT2 = 3,
    FEATURE_HARDWARE_OPTIONS = 4,
    FEATURE_OPTIONS = 5,
};

enum FeatureLevel
{
    FEATURE_LEVEL_10_0 = 0xa000,
    FEATURE_LEVEL_10_1 = 0xa100,
    FEATURE_LEVEL_11_0 = 0xb000,
    FEATURE_LEVEL_11_1 = 0xb100,
    FEATURE_LEVEL_12_0 = 0xc000,
    FEATURE_LEVEL_12_1 = 0xc100,
};

enum FillMode
{
    FILL_WIREFRAME = 2,
    FILL_SOLID = 3,
};

enum Filter
{
    FILTER_MIN_MAG_MIP_POINT = 0,
    FILTER_MIN_MAG_MIP_LINEAR = 0x15,
    FILTER_ANISOTROPIC = 0x55,
    FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT = 0x94,
    FILTER_COMPARISON_ANISOTROPIC = 0xd5,
};

enum FormatSupport
{
    FORMAT_SUPPORT_BUFFER = 0x1,
    FORMAT_SUPPORT_IA_VERTEX_BUFFER = 0x2,
    FORMAT_SUPPORT_IA_INDEX_BUFFER = 0x4,
    FORMAT_SUPPORT_TEXTURE1D = 0x10,
    FORMAT_SUPPORT_TEXTURE2D = 0x20,
    FORMAT_SUPPORT_TEXTURE3D = 0x40,
    FORMAT_SUPPORT_TEXTURECUBE = 0x80,
    FORMAT_SUPPORT_SHADER_LOAD = 0x100,
    FORMAT_SUPPORT_SHADER_SAMPLE = 0x200,
    FORMAT_SUPPORT_SHADER_SAMPLE_COMPARISON = 0x400,
    FORMAT_SUPPORT_MIP = 0x1000,
    FORMAT_SUPPORT_MIP_AUTOGEN = 0x2000,
    FORMAT_SUPPORT_RENDER_TARGET = 0x4000,
    FORMAT_SUPPORT_BLENDABLE = 0x8000,
    FORMAT_SUPPORT_DEPTH_STENCIL = 0x10000,
    FORMAT_SUPPORT_CPU_LOCKABLE = 0x20000,
    FORMAT_SUPPORT_MULTISAMPLE_RESOLVE = 0x40000,
    FORMAT_SUPPORT_DISPLAY = 0x80000,
    FORMAT_SUPPORT_CAST_WITHIN_BIT_LAYOUT = 0x100000,
    FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET = 0x200000,
    FORMAT_SUPPORT_MULTISAMPLE_LOAD = 0x400000,
    FORMAT_SUPPORT_SHADER_GATHER = 0x800000,
    FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW = 0x2000000,
    FORMAT_SUPPORT_SHADER_GATHER_COMPARISON = 0x4000000,
};

enum FormatSupport2
{
    FORMAT_SUPPORT2_UAV_ATOMIC_ADD = 0x1,
    FORMAT_SUPPORT2_UAV_ATOMIC_BITWISE_OPS = 0x2,
    FORMAT_SUPPORT2_UAV_ATOMIC_COMPARE_STORE_OR_COMPARE_EXCHANGE = 0x4,
    FORMAT_SUPPORT2_UAV_ATOMIC_EXCHANGE = 0x8,
    FORMAT_SUPPORT2_UAV_ATOMIC_SIGNED_MIN_OR_MAX = 0x10,
    FORMAT_SUPPORT2_UAV_ATOMIC_UNSIGNED_MIN_OR_MAX = 0x20,
    FORMAT_SUPPORT2_UAV_TYPED_LOAD = 0x40,
    FORMAT_SUPPORT2_UAV_TYPED_STORE = 0x80,
};

enum InputClassification
{
    INPUT_PER_VERTEX_DATA = 0,
    INPUT_PER_INSTANCE_DATA = 1,
};

enum LegacyBlend
{
    LEGACY_BLEND_ZERO = 1,
    LEGACY_BLEND_ONE = 2,
    LEGACY_BLEND_SRCCOLOR = 3,
    LEGACY_BLEND_INVSRCCOLOR = 4,
    LEGACY_BLEND_SRCALPHA = 5,
    LEGACY_BLEND_INVSRCALPHA = 6,
    LEGACY_BLEND_DESTALPHA = 7,
    LEGACY_BLEND_INVDESTALPHA = 8,
    LEGACY_BLEND_DESTCOLOR = 9,
    LEGACY_BLEND_INVDESTCOLOR = 10,
    LEGACY_BLEND_SRCALPHASAT = 11,
    LEGACY_BLEND_BOTHSRCALPHA = 12,
    LEGACY_BLEND_BOTHINVSRCALPHA = 13,
    LEGACY_BLEND_BLENDFACTOR = 14,
    LEGACY_BLEND_INVBLENDFACTOR = 15,
    LEGACY_BLEND_SRCCOLOR2 = 16,
    LEGACY_BLEND_INVSRCCOLOR2 = 17,
};

enum LegacyBlendOp
{
    LEGACY_BLENDOP_ADD = 1,
    LEGACY_BLENDOP_SUBTRACT = 2,
    LEGACY_BLENDOP_REVSUBTRACT = 3,
    LEGACY_BLENDOP_MIN = 4,
    LEGACY_BLENDOP_MAX = 5,
};

enum LegacyCull
{
    LEGACY_CULL_NONE = 1,
    LEGACY_CULL_CW = 2,
    LEGACY_CULL_CCW = 3,
};

enum LegacyFillMode
{
    LEGACY_FILL_WIREFRAME = 2,
    LEGACY_FILL_SOLID = 3,
};

enum LegacyStencilOp
{
    LEGACY_STENCILOP_KEEP = 1,
    LEGACY_STENCILOP_ZERO = 2,
    LEGACY_STENCILOP_REPLACE = 3,
    LEGACY_STENCILOP_INCRSAT = 4,
    LEGACY_STENCILOP_DECRSAT = 5,
    LEGACY_STENCILOP_INVERT = 6,
    LEGACY_STENCILOP_INCR = 7,
    LEGACY_STENCILOP_DECR = 8,
};

enum Lighttype
{
    LIGHT_POINT = 1,
};

enum Map
{
    MAP_READ = 1,
    MAP_WRITE = 2,
    MAP_READ_WRITE = 3,
    MAP_WRITE_DISCARD = 4,
    MAP_WRITE_NO_OVERWRITE = 5,
};

enum MapFlag
{
    MAP_FLAG_DO_NOT_WAIT = 0x100000L,
};

enum MessageCategory
{
};

enum MessageId
{
};

enum MessageSeverity
{
};

enum ModeRotation
{
    MODE_ROTATION_IDENTITY = 1,
};

enum ModeScaling
{
};

enum ModeScanlineOrder
{
};

enum Pool
{
    POOL_DEFAULT = 0,
    POOL_MANAGED = 1,
    POOL_SYSTEMMEM = 2,
    POOL_SCRATCH = 3,
};

enum PrimitiveTopology
{
    PRIMITIVE_TOPOLOGY_UNDEFINED = 0,
    PRIMITIVE_TOPOLOGY_POINTLIST = 1,
    PRIMITIVE_TOPOLOGY_LINELIST = 2,
    PRIMITIVE_TOPOLOGY_LINESTRIP = 3,
    PRIMITIVE_TOPOLOGY_TRIANGLELIST = 4,
    PRIMITIVE_TOPOLOGY_TRIANGLESTRIP = 5,
    PRIMITIVE_TOPOLOGY_LINELIST_ADJ = 10,
    PRIMITIVE_TOPOLOGY_LINESTRIP_ADJ = 11,
    PRIMITIVE_TOPOLOGY_TRIANGLELIST_ADJ = 12,
    PRIMITIVE_TOPOLOGY_TRIANGLESTRIP_ADJ = 13,
    PRIMITIVE_TOPOLOGY_1_CONTROL_POINT_PATCHLIST = 33,
    PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST = 35,
    PRIMITIVE_TOPOLOGY_32_CONTROL_POINT_PATCHLIST = 64,
};

enum PrimitiveType
{
    PT_POINTLIST = 1,
    PT_LINELIST = 2,
    PT_LINESTRIP = 3,
    PT_TRIANGLELIST = 4,
    PT_TRIANGLESTRIP = 5,
    PT_TRIANGLEFAN = 6,
    PT_FORCE_DWORD = 0x7fffffff,
};

enum QueryType
{
    QUERY_EVENT = 0,
    QUERY_OCCLUSION = 1,
    QUERY_TIMESTAMP = 2,
    QUERY_TIMESTAMP_DISJOINT = 3,
    QUERY_PIPELINE_STATISTICS = 4,
    QUERY_OCCLUSION_PREDICATE = 5,
    QUERY_SO_STATISTICS = 6,
    QUERY_SO_OVERFLOW_PREDICATE = 7,
    QUERY_SO_STATISTICS_STREAM0 = 8,
    QUERY_SO_OVERFLOW_PREDICATE_STREAM0 = 9,
    QUERY_SO_STATISTICS_STREAM1 = 10,
    QUERY_SO_OVERFLOW_PREDICATE_STREAM1 = 11,
    QUERY_SO_STATISTICS_STREAM2 = 12,
    QUERY_SO_OVERFLOW_PREDICATE_STREAM2 = 13,
    QUERY_SO_STATISTICS_STREAM3 = 14,
    QUERY_SO_OVERFLOW_PREDICATE_STREAM3 = 15,
};

enum RaytracingTier
{
};

enum RenderStateType
{
    RS_ZENABLE = 7,
    RS_FILLMODE = 8,
    RS_SHADEMODE = 9,
    RS_ZWRITEENABLE = 14,
    RS_ALPHATESTENABLE = 15,
    RS_SRCBLEND = 19,
    RS_DESTBLEND = 20,
    RS_CULLMODE = 22,
    RS_ZFUNC = 23,
    RS_ALPHAREF = 24,
    RS_ALPHAFUNC = 25,
    RS_ALPHABLENDENABLE = 27,
    RS_FOGENABLE = 28,
    RS_STENCILENABLE = 52,
    RS_STENCILFAIL = 53,
    RS_STENCILZFAIL = 54,
    RS_STENCILPASS = 55,
    RS_STENCILFUNC = 56,
    RS_STENCILREF = 57,
    RS_STENCILMASK = 58,
    RS_STENCILWRITEMASK = 59,
    RS_TEXTUREFACTOR = 60,
    RS_LIGHTING = 137,
    RS_CLIPPLANEENABLE = 152,
    RS_COLORWRITEENABLE = 168,
    RS_BLENDOP = 171,
    RS_SCISSORTESTENABLE = 174,
    RS_SLOPESCALEDEPTHBIAS = 175,
    RS_TWOSIDEDSTENCILMODE = 185,
    RS_CCW_STENCILFAIL = 186,
    RS_CCW_STENCILZFAIL = 187,
    RS_CCW_STENCILPASS = 188,
    RS_CCW_STENCILFUNC = 189,
    RS_COLORWRITEENABLE1 = 190,
    RS_COLORWRITEENABLE2 = 191,
    RS_COLORWRITEENABLE3 = 192,
    RS_DEPTHBIAS = 195,
    RS_SEPARATEALPHABLENDENABLE = 206,
    RS_SRCBLENDALPHA = 207,
    RS_DESTBLENDALPHA = 208,
    RS_BLENDOPALPHA = 209,
};

enum Residency
{
    RESIDENCY_FULLY_RESIDENT = 1,
};

enum ResourceDimension
{
    RESOURCE_DIMENSION_UNKNOWN = 0,
    RESOURCE_DIMENSION_BUFFER = 1,
    RESOURCE_DIMENSION_TEXTURE1D = 2,
    RESOURCE_DIMENSION_TEXTURE2D = 3,
    RESOURCE_DIMENSION_TEXTURE3D = 4,
};

enum ResourceMiscFlag
{
    RESOURCE_MISC_GENERATE_MIPS = 0x1L,
    RESOURCE_MISC_SHARED = 0x2L,
    RESOURCE_MISC_TEXTURECUBE = 0x4L,
    RESOURCE_MISC_DRAWINDIRECT_ARGS = 0x10L,
    RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS = 0x20L,
    RESOURCE_MISC_BUFFER_STRUCTURED = 0x40L,
    RESOURCE_MISC_RESOURCE_CLAMP = 0x80L,
    RESOURCE_MISC_SHARED_KEYEDMUTEX = 0x100L,
    RESOURCE_MISC_GDI_COMPATIBLE = 0x200L,
};

enum Resourcetype
{
    RTYPE_CUBETEXTURE = 5,
};

enum RtvDimension
{
    RTV_DIMENSION_UNKNOWN = 0,
    RTV_DIMENSION_BUFFER = 1,
    RTV_DIMENSION_TEXTURE1D = 2,
    RTV_DIMENSION_TEXTURE1DARRAY = 3,
    RTV_DIMENSION_TEXTURE2D = 4,
    RTV_DIMENSION_TEXTURE2DARRAY = 5,
    RTV_DIMENSION_TEXTURE2DMS = 6,
    RTV_DIMENSION_TEXTURE2DMSARRAY = 7,
    RTV_DIMENSION_TEXTURE3D = 8,
};

enum SamplerStateType
{
    SAMP_ADDRESSU = 1,
    SAMP_ADDRESSV = 2,
    SAMP_ADDRESSW = 3,
    SAMP_BORDERCOLOR = 4,
    SAMP_MAGFILTER = 5,
    SAMP_MINFILTER = 6,
    SAMP_MIPFILTER = 7,
    SAMP_MIPMAPLODBIAS = 8,
    SAMP_MAXMIPLEVEL = 9,
    SAMP_MAXANISOTROPY = 10,
};

enum Scaling
{
    SCALING_STRETCH = 0,
};

enum Shademode
{
    SHADE_GOURAUD = 2,
};

enum ShaderModel
{
};

enum ShadingRate
{
    SHADING_RATE_1X1 = 0,
    SHADING_RATE_2X2 = 0x5,
    SHADING_RATE_4X4 = 0xa,
};

enum ShadingRateCombiner
{
    SHADING_RATE_COMBINER_PASSTHROUGH = 0,
    SHADING_RATE_COMBINER_MIN = 2,
};

enum SrvDimension
{
    SRV_DIMENSION_TEXTURE2D = 4,
    SRV_DIMENSION_TEXTURE2DARRAY = 5,
    SRV_DIMENSION_TEXTURE2DMS = 6,
    SRV_DIMENSION_TEXTURE2DMSARRAY = 7,
    SRV_DIMENSION_TEXTURE3D = 8,
    SRV_DIMENSION_TEXTURECUBE = 9,
    SRV_DIMENSION_BUFFER = 1,
    SRV_DIMENSION_TEXTURE1D = 2,
    SRV_DIMENSION_TEXTURE1DARRAY = 3,
    SRV_DIMENSION_TEXTURECUBEARRAY = 10,
    SRV_DIMENSION_BUFFEREX = 11,
};

enum StandardMultisampleQualityLevels
{
    STANDARD_MULTISAMPLE_PATTERN = 0xffffffff,
};

enum StencilOp
{
    STENCIL_OP_KEEP = 1,
    STENCIL_OP_ZERO = 2,
    STENCIL_OP_REPLACE = 3,
    STENCIL_OP_INCR_SAT = 4,
    STENCIL_OP_DECR_SAT = 5,
    STENCIL_OP_INVERT = 6,
    STENCIL_OP_INCR = 7,
    STENCIL_OP_DECR = 8,
};

enum SwapChainFlag
{
    SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH = 2,
    SWAP_CHAIN_FLAG_ALLOW_TEARING = 2048,
};

enum SwapEffect
{
    SWAP_EFFECT_DISCARD = 0,
    SWAP_EFFECT_FLIP_SEQUENTIAL = 3,
    SWAP_EFFECT_FLIP_DISCARD = 4,
};

enum SystemValueName
{
    NAME_UNDEFINED = 0,
};

enum TextureAddress
{
    TADDRESS_WRAP = 1,
    TADDRESS_MIRROR = 2,
    TADDRESS_CLAMP = 3,
    TADDRESS_BORDER = 4,
    TADDRESS_MIRRORONCE = 5,
};

enum TextureAddressMode
{
    TEXTURE_ADDRESS_WRAP = 1,
    TEXTURE_ADDRESS_MIRROR = 2,
    TEXTURE_ADDRESS_CLAMP = 3,
    TEXTURE_ADDRESS_BORDER = 4,
    TEXTURE_ADDRESS_MIRROR_ONCE = 5,
};

enum TextureFilterType
{
    TEXF_NONE = 0,
    TEXF_POINT = 1,
    TEXF_LINEAR = 2,
    TEXF_ANISOTROPIC = 3,
    TEXF_PYRAMIDALQUAD = 6,
    TEXF_GAUSSIANQUAD = 7,
};

enum TextureOp
{
    TOP_DISABLE = 1,
    TOP_SELECTARG1 = 2,
    TOP_SELECTARG2 = 3,
    TOP_MODULATE = 4,
    TOP_MODULATE2X = 5,
    TOP_MODULATE4X = 6,
    TOP_BLENDDIFFUSEALPHA = 12,
    TOP_BLENDTEXTUREALPHA = 13,
};

enum TextureStageStateType
{
    TSS_COLOROP = 1,
    TSS_COLORARG1 = 2,
    TSS_COLORARG2 = 3,
    TSS_ALPHAOP = 4,
    TSS_ALPHAARG1 = 5,
    TSS_ALPHAARG2 = 6,
    TSS_TEXCOORDINDEX = 11,
    TSS_TEXTURETRANSFORMFLAGS = 24,
    TSS_COLORARG0 = 26,
    TSS_ALPHAARG0 = 27,
};

enum Texturetransformflags
{
    TTFF_DISABLE = 0,
    TTFF_COUNT2 = 2,
    TTFF_COUNT3 = 3,
    TTFF_PROJECTED = 256,
};

enum Transformstatetype
{
    TS_VIEW = 2,
    TS_PROJECTION = 3,
    TS_TEXTURE0 = 16,
};

enum UavDimension
{
    UAV_DIMENSION_UNKNOWN = 0,
    UAV_DIMENSION_BUFFER = 1,
    UAV_DIMENSION_TEXTURE1D = 2,
    UAV_DIMENSION_TEXTURE1DARRAY = 3,
    UAV_DIMENSION_TEXTURE2D = 4,
    UAV_DIMENSION_TEXTURE2DARRAY = 5,
    UAV_DIMENSION_TEXTURE3D = 8,
};

enum Usage
{
    USAGE_DEFAULT = 0,
    USAGE_IMMUTABLE = 1,
    USAGE_DYNAMIC = 2,
    USAGE_STAGING = 3,
};

enum Zbuffertype
{
    ZB_FALSE = 0,
    ZB_TRUE = 1,
};

inline constexpr unsigned APPEND_ALIGNED_ELEMENT = 0xffffffff;
inline constexpr int COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT = 14;
inline constexpr int COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT = 128;
inline constexpr int COMMONSHADER_SAMPLER_SLOT_COUNT = 16;
inline constexpr int COMPILE_DEBUG = 1;
inline constexpr int COMPILE_ENABLE_BACKWARDS_COMPATIBILITY = 4096;
inline constexpr int COMPILE_OPTIMIZATION_LEVEL3 = 32768;
inline constexpr int COMPILE_PACK_MATRIX_ROW_MAJOR = 8;
inline constexpr HRESULT ERR_DEVICE_HUNG = static_cast<HRESULT>(0x887A0006);
inline constexpr HRESULT ERR_DEVICE_REMOVED = static_cast<HRESULT>(0x887A0005);
inline constexpr HRESULT ERR_DEVICE_RESET = static_cast<HRESULT>(0x887A0007);
inline constexpr HRESULT ERR_DRIVER_INTERNAL_ERROR = static_cast<HRESULT>(0x887A0020);
inline constexpr HRESULT ERR_FRAME_STATISTICS_DISJOINT = static_cast<HRESULT>(0x887A000B);
inline constexpr HRESULT ERR_INVALID_CALL = static_cast<HRESULT>(0x887A0001);
inline constexpr HRESULT ERR_MORE_DATA = static_cast<HRESULT>(0x887A0003);
inline constexpr HRESULT ERR_NOT_FOUND = static_cast<HRESULT>(0x887A0002);
inline constexpr HRESULT ERR_UNSUPPORTED = static_cast<HRESULT>(0x887A0004);
inline constexpr HRESULT ERR_WAS_STILL_DRAWING = static_cast<HRESULT>(0x887A000A);
inline constexpr float FLOAT32_MAX = 3.40282347e+38f;
inline constexpr int IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT = 32;
inline constexpr unsigned KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL = 0xffffffff;
inline constexpr unsigned KEEP_UNORDERED_ACCESS_VIEWS = 0xffffffff;
inline constexpr long LEGACY_CLEAR_STENCIL = 0x00000004l;
inline constexpr long LEGACY_CLEAR_ZBUFFER = 0x00000002l;
inline constexpr long LEGACY_USAGE_DEPTHSTENCIL = 0x00000002L;
inline constexpr long LEGACY_USAGE_RENDERTARGET = 0x00000001L;
inline constexpr HRESULT OK = static_cast<HRESULT>(0x00000000);
inline constexpr long PRASTERCAPS_FOGTABLE = 0x00000100L;
inline constexpr unsigned long PRESENT_ALLOW_TEARING = 0x00000200UL;
inline constexpr unsigned long PRESENT_TEST = 0x00000001UL;
inline constexpr int RAYTRACING_INSTANCE_DESCS_BYTE_ALIGNMENT = 16;
inline constexpr int REQ_CONSTANT_BUFFER_ELEMENT_COUNT = 4096;
inline constexpr int REQ_MAXANISOTROPY = 16;
inline constexpr int REQ_TEXTURE2D_U_OR_V_DIMENSION = 16384;
inline constexpr int SIMULTANEOUS_RENDER_TARGET_COUNT = 8;
inline constexpr int SO_BUFFER_SLOT_COUNT = 4;
inline constexpr HRESULT STATUS_OCCLUDED = static_cast<HRESULT>(0x087A0001);
inline constexpr int TA_CURRENT = 0x00000001;
inline constexpr int TA_DIFFUSE = 0x00000000;
inline constexpr int TA_TEXTURE = 0x00000002;
inline constexpr int TA_TFACTOR = 0x00000003;
inline constexpr int TSS_TCI_CAMERASPACENORMAL = 0x00010000;
inline constexpr int TSS_TCI_CAMERASPACEPOSITION = 0x00020000;
inline constexpr int TSS_TCI_CAMERASPACEREFLECTIONVECTOR = 0x00030000;
inline constexpr int TSS_TCI_PASSTHRU = 0x00000000;
inline constexpr int TS_WORLD = 256;
inline constexpr int UAV_SLOT_COUNT = 64;
inline constexpr unsigned long USAGE_RENDER_TARGET_OUTPUT = 0x00000020UL;
inline constexpr unsigned long USAGE_UNORDERED_ACCESS = 0x00000400UL;
inline constexpr int VERTEXTEXTURESAMPLER0 = 257;
inline constexpr int VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE = 16;

using GpuVirtualAddress = UINT64;
using Rect = RECT;
using SwapChainUsage = UINT;

struct RenderTargetBlendDesc
{
    BOOL BlendEnable;
    gvk::Blend SrcBlend;
    gvk::Blend DestBlend;
    gvk::BlendOp BlendOp;
    gvk::Blend SrcBlendAlpha;
    gvk::Blend DestBlendAlpha;
    gvk::BlendOp BlendOpAlpha;
    UINT8 RenderTargetWriteMask;
};

struct BlendDesc
{
    BOOL AlphaToCoverageEnable;
    BOOL IndependentBlendEnable;
    gvk::RenderTargetBlendDesc RenderTarget[8];
};

struct Box
{
    UINT left;
    UINT top;
    UINT front;
    UINT right;
    UINT bottom;
    UINT back;
};

struct BufferexSrv
{
    UINT FirstElement;
    UINT NumElements;
    UINT Flags;
};

struct BufferDesc
{
    UINT ByteWidth;
    gvk::Usage Usage;
    UINT BindFlags;
    UINT CPUAccessFlags;
    UINT MiscFlags;
    UINT StructureByteStride;
};

struct BufferRtv
{
    union
    {
        UINT FirstElement;
        UINT ElementOffset;
    } ;
    union
    {
        UINT NumElements;
        UINT ElementWidth;
    } ;
};

struct BufferSrv
{
    union
    {
        UINT FirstElement;
        UINT ElementOffset;
    } ;
    union
    {
        UINT NumElements;
        UINT ElementWidth;
    } ;
};

struct BufferUav
{
    UINT FirstElement;
    UINT NumElements;
    UINT Flags;
};

struct CounterDesc
{
    gvk::CounterKind Counter;
    UINT MiscFlags;
};

struct CounterInfo
{
    gvk::CounterKind LastDeviceDependentCounter;
    UINT NumSimultaneousCounters;
    UINT8 NumDetectableParallelUnits;
};

struct DepthStencilOpDesc
{
    gvk::StencilOp StencilFailOp;
    gvk::StencilOp StencilDepthFailOp;
    gvk::StencilOp StencilPassOp;
    gvk::ComparisonFunc StencilFunc;
};

struct DepthStencilDesc
{
    BOOL DepthEnable;
    gvk::DepthWriteMask DepthWriteMask;
    gvk::ComparisonFunc DepthFunc;
    BOOL StencilEnable;
    UINT8 StencilReadMask;
    UINT8 StencilWriteMask;
    gvk::DepthStencilOpDesc FrontFace;
    gvk::DepthStencilOpDesc BackFace;
};

struct Tex1DDsv
{
    UINT MipSlice;
};

struct Tex1DArrayDsv
{
    UINT MipSlice;
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct Tex2DDsv
{
    UINT MipSlice;
};

struct Tex2DArrayDsv
{
    UINT MipSlice;
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct Tex2DmsDsv
{
    UINT UnusedField_NothingToDefine;
};

struct Tex2DmsArrayDsv
{
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct DepthStencilViewDesc
{
    gvk::Format Format;
    gvk::DsvDimension ViewDimension;
    UINT Flags;
    union
    {
        gvk::Tex1DDsv Texture1D;
        gvk::Tex1DArrayDsv Texture1DArray;
        gvk::Tex2DDsv Texture2D;
        gvk::Tex2DArrayDsv Texture2DArray;
        gvk::Tex2DmsDsv Texture2DMS;
        gvk::Tex2DmsArrayDsv Texture2DMSArray;
    } ;
};

struct FeatureDataHardwareOptions
{
    BOOL ComputeShaders_Plus_RawAndStructuredBuffers_Via_Shader_4_x;
};

struct FeatureDataOptions
{
    BOOL OutputMergerLogicOp;
    BOOL UAVOnlyRenderingForcedSampleCount;
    BOOL DiscardAPIsSeenByDriver;
    BOOL FlagsForUpdateAndCopySeenByDriver;
    BOOL ClearView;
    BOOL CopyWithOverlap;
    BOOL ConstantBufferPartialUpdate;
    BOOL ConstantBufferOffsetting;
    BOOL MapNoOverwriteOnDynamicConstantBuffer;
    BOOL MapNoOverwriteOnDynamicBufferSRV;
    BOOL MultisampleRTVWithForcedSampleCountOne;
    BOOL SAD4ShaderInstructions;
    BOOL ExtendedDoublesShaderInstructions;
    BOOL ExtendedResourceSharing;
};

struct FeatureDataDoubles
{
    BOOL DoublePrecisionFloatShaderOps;
};

struct FeatureDataFormatSupport
{
    gvk::Format InFormat;
    UINT OutFormatSupport;
};

struct FeatureDataFormatSupport2
{
    gvk::Format InFormat;
    UINT OutFormatSupport2;
};

struct FeatureDataThreading
{
    BOOL DriverConcurrentCreates;
    BOOL DriverCommandLists;
};

struct InputElementDesc
{
    LPCSTR SemanticName;
    UINT SemanticIndex;
    gvk::Format Format;
    UINT InputSlot;
    UINT AlignedByteOffset;
    gvk::InputClassification InputSlotClass;
    UINT InstanceDataStepRate;
};

struct MappedSubresource
{
    void *pData;
    UINT RowPitch;
    UINT DepthPitch;
};

struct Message
{
    gvk::MessageCategory Category;
    gvk::MessageSeverity Severity;
    gvk::MessageId ID;
    _Field_size_(DescriptionByteLength) const char *pDescription;
    SIZE_T DescriptionByteLength;
};

struct QueryDataPipelineStatistics
{
    UINT64 IAVertices;
    UINT64 IAPrimitives;
    UINT64 VSInvocations;
    UINT64 GSInvocations;
    UINT64 GSPrimitives;
    UINT64 CInvocations;
    UINT64 CPrimitives;
    UINT64 PSInvocations;
    UINT64 HSInvocations;
    UINT64 DSInvocations;
    UINT64 CSInvocations;
};

struct QueryDataSoStatistics
{
    UINT64 NumPrimitivesWritten;
    UINT64 PrimitivesStorageNeeded;
};

struct QueryDataTimestampDisjoint
{
    UINT64 Frequency;
    BOOL Disjoint;
};

struct QueryDesc
{
    gvk::QueryType Query;
    UINT MiscFlags;
};

struct RasterizerDesc
{
    gvk::FillMode FillMode;
    gvk::CullMode CullMode;
    BOOL FrontCounterClockwise;
    INT DepthBias;
    FLOAT DepthBiasClamp;
    FLOAT SlopeScaledDepthBias;
    BOOL DepthClipEnable;
    BOOL ScissorEnable;
    BOOL MultisampleEnable;
    BOOL AntialiasedLineEnable;
};

struct Tex1DRtv
{
    UINT MipSlice;
};

struct Tex1DArrayRtv
{
    UINT MipSlice;
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct Tex2DRtv
{
    UINT MipSlice;
};

struct Tex2DArrayRtv
{
    UINT MipSlice;
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct Tex2DmsRtv
{
    UINT UnusedField_NothingToDefine;
};

struct Tex2DmsArrayRtv
{
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct Tex3DRtv
{
    UINT MipSlice;
    UINT FirstWSlice;
    UINT WSize;
};

struct RenderTargetViewDesc
{
    gvk::Format Format;
    gvk::RtvDimension ViewDimension;
    union
    {
        gvk::BufferRtv Buffer;
        gvk::Tex1DRtv Texture1D;
        gvk::Tex1DArrayRtv Texture1DArray;
        gvk::Tex2DRtv Texture2D;
        gvk::Tex2DArrayRtv Texture2DArray;
        gvk::Tex2DmsRtv Texture2DMS;
        gvk::Tex2DmsArrayRtv Texture2DMSArray;
        gvk::Tex3DRtv Texture3D;
    } ;
};

struct SamplerDesc
{
    gvk::Filter Filter;
    gvk::TextureAddressMode AddressU;
    gvk::TextureAddressMode AddressV;
    gvk::TextureAddressMode AddressW;
    FLOAT MipLODBias;
    UINT MaxAnisotropy;
    gvk::ComparisonFunc ComparisonFunc;
    FLOAT BorderColor[4];
    FLOAT MinLOD;
    FLOAT MaxLOD;
};

struct Tex1DSrv
{
    UINT MostDetailedMip;
    UINT MipLevels;
};

struct Tex1DArraySrv
{
    UINT MostDetailedMip;
    UINT MipLevels;
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct Tex2DSrv
{
    UINT MostDetailedMip;
    UINT MipLevels;
};

struct Tex2DArraySrv
{
    UINT MostDetailedMip;
    UINT MipLevels;
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct Tex2DmsSrv
{
    UINT UnusedField_NothingToDefine;
};

struct Tex2DmsArraySrv
{
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct Tex3DSrv
{
    UINT MostDetailedMip;
    UINT MipLevels;
};

struct TexcubeSrv
{
    UINT MostDetailedMip;
    UINT MipLevels;
};

struct TexcubeArraySrv
{
    UINT MostDetailedMip;
    UINT MipLevels;
    UINT First2DArrayFace;
    UINT NumCubes;
};

struct ShaderResourceViewDesc
{
    gvk::Format Format;
    gvk::SrvDimension ViewDimension;
    union
    {
        gvk::BufferSrv Buffer;
        gvk::Tex1DSrv Texture1D;
        gvk::Tex1DArraySrv Texture1DArray;
        gvk::Tex2DSrv Texture2D;
        gvk::Tex2DArraySrv Texture2DArray;
        gvk::Tex2DmsSrv Texture2DMS;
        gvk::Tex2DmsArraySrv Texture2DMSArray;
        gvk::Tex3DSrv Texture3D;
        gvk::TexcubeSrv TextureCube;
        gvk::TexcubeArraySrv TextureCubeArray;
        gvk::BufferexSrv BufferEx;
    } ;
};

struct SoDeclarationEntry
{
    UINT Stream;
    LPCSTR SemanticName;
    UINT SemanticIndex;
    BYTE StartComponent;
    BYTE ComponentCount;
    BYTE OutputSlot;
};

struct SubresourceData
{
    const void *pSysMem;
    UINT SysMemPitch;
    UINT SysMemSlicePitch;
};

struct Tex1DArrayUav
{
    UINT MipSlice;
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct Tex1DUav
{
    UINT MipSlice;
};

struct Tex2DArrayUav
{
    UINT MipSlice;
    UINT FirstArraySlice;
    UINT ArraySize;
};

struct Tex2DUav
{
    UINT MipSlice;
};

struct Tex3DUav
{
    UINT MipSlice;
    UINT FirstWSlice;
    UINT WSize;
};

struct Texture1DDesc
{
    UINT Width;
    UINT MipLevels;
    UINT ArraySize;
    gvk::Format Format;
    gvk::Usage Usage;
    UINT BindFlags;
    UINT CPUAccessFlags;
    UINT MiscFlags;
};

struct SampleDesc
{
    UINT Count;
    UINT Quality;
};

struct Texture2DDesc
{
    UINT Width;
    UINT Height;
    UINT MipLevels;
    UINT ArraySize;
    gvk::Format Format;
    gvk::SampleDesc SampleDesc;
    gvk::Usage Usage;
    UINT BindFlags;
    UINT CPUAccessFlags;
    UINT MiscFlags;
};

struct Texture3DDesc
{
    UINT Width;
    UINT Height;
    UINT Depth;
    UINT MipLevels;
    gvk::Format Format;
    gvk::Usage Usage;
    UINT BindFlags;
    UINT CPUAccessFlags;
    UINT MiscFlags;
};

struct UnorderedAccessViewDesc
{
    gvk::Format Format;
    gvk::UavDimension ViewDimension;
    union
    {
        gvk::BufferUav Buffer;
        gvk::Tex1DUav Texture1D;
        gvk::Tex1DArrayUav Texture1DArray;
        gvk::Tex2DUav Texture2D;
        gvk::Tex2DArrayUav Texture2DArray;
        gvk::Tex3DUav Texture3D;
    } ;
};

struct Viewport
{
    FLOAT TopLeftX;
    FLOAT TopLeftY;
    FLOAT Width;
    FLOAT Height;
    FLOAT MinDepth;
    FLOAT MaxDepth;
};

struct RaytracingInstanceDesc
{
    FLOAT Transform[3][4];
    UINT InstanceID : 24;
    UINT InstanceMask : 8;
    UINT InstanceContributionToHitGroupIndex : 24;
    UINT Flags : 8;
    gvk::GpuVirtualAddress AccelerationStructure;
};

struct Vshadercaps20
{
    DWORD Caps;
    INT DynamicFlowControlDepth;
    INT NumTemps;
    INT StaticFlowControlDepth;
};

struct Pshadercaps20
{
    DWORD Caps;
    INT DynamicFlowControlDepth;
    INT NumTemps;
    INT StaticFlowControlDepth;
    INT NumInstructionSlots;
};

struct Caps9
{
    gvk::Devtype DeviceType;
    UINT AdapterOrdinal;
    DWORD Caps;
    DWORD Caps2;
    DWORD Caps3;
    DWORD PresentationIntervals;
    DWORD CursorCaps;
    DWORD DevCaps;
    DWORD PrimitiveMiscCaps;
    DWORD RasterCaps;
    DWORD ZCmpCaps;
    DWORD SrcBlendCaps;
    DWORD DestBlendCaps;
    DWORD AlphaCmpCaps;
    DWORD ShadeCaps;
    DWORD TextureCaps;
    DWORD TextureFilterCaps;
    DWORD CubeTextureFilterCaps;
    DWORD VolumeTextureFilterCaps;
    DWORD TextureAddressCaps;
    DWORD VolumeTextureAddressCaps;
    DWORD LineCaps;
    DWORD MaxTextureWidth, MaxTextureHeight;
    DWORD MaxVolumeExtent;
    DWORD MaxTextureRepeat;
    DWORD MaxTextureAspectRatio;
    DWORD MaxAnisotropy;
    float MaxVertexW;
    float GuardBandLeft;
    float GuardBandTop;
    float GuardBandRight;
    float GuardBandBottom;
    float ExtentsAdjust;
    DWORD StencilCaps;
    DWORD FVFCaps;
    DWORD TextureOpCaps;
    DWORD MaxTextureBlendStages;
    DWORD MaxSimultaneousTextures;
    DWORD VertexProcessingCaps;
    DWORD MaxActiveLights;
    DWORD MaxUserClipPlanes;
    DWORD MaxVertexBlendMatrices;
    DWORD MaxVertexBlendMatrixIndex;
    float MaxPointSize;
    DWORD MaxPrimitiveCount;
    DWORD MaxVertexIndex;
    DWORD MaxStreams;
    DWORD MaxStreamStride;
    DWORD VertexShaderVersion;
    DWORD MaxVertexShaderConst;
    DWORD PixelShaderVersion;
    float PixelShader1xMaxValue;
    DWORD DevCaps2;
    float MaxNpatchTessellationLevel;
    DWORD Reserved5;
    UINT MasterAdapterOrdinal;
    UINT AdapterOrdinalInGroup;
    UINT NumberOfAdaptersInGroup;
    DWORD DeclTypes;
    DWORD NumSimultaneousRTs;
    DWORD StretchRectFilterCaps;
    gvk::Vshadercaps20 VS20Caps;
    gvk::Pshadercaps20 PS20Caps;
    DWORD VertexTextureFilterCaps;
    DWORD MaxVShaderInstructionsExecuted;
    DWORD MaxPShaderInstructionsExecuted;
    DWORD MaxVertexShader30InstructionSlots;
    DWORD MaxPixelShader30InstructionSlots;
};

struct ShaderMacro
{
    LPCSTR Name;
    LPCSTR Definition;
};

struct FrameStatistics
{
    UINT PresentCount;
    UINT PresentRefreshCount;
    UINT SyncRefreshCount;
    LARGE_INTEGER SyncQPCTime;
    LARGE_INTEGER SyncGPUTime;
};

struct Rational
{
    UINT Numerator;
    UINT Denominator;
};

struct ModeDesc
{
    UINT Width;
    UINT Height;
    gvk::Rational RefreshRate;
    gvk::Format Format;
    gvk::ModeScanlineOrder ScanlineOrdering;
    gvk::ModeScaling Scaling;
};

struct PresentParameters
{
    UINT DirtyRectsCount;
    _Field_size_full_opt_(DirtyRectsCount) RECT *pDirtyRects;
    RECT *pScrollRect;
    POINT *pScrollOffset;
};

struct SharedResource
{
    HANDLE Handle;
};

struct SurfaceDesc
{
    UINT Width;
    UINT Height;
    gvk::Format Format;
    gvk::SampleDesc SampleDesc;
};

struct SwapChainDesc
{
    gvk::ModeDesc BufferDesc;
    gvk::SampleDesc SampleDesc;
    gvk::SwapChainUsage BufferUsage;
    UINT BufferCount;
    HWND OutputWindow;
    BOOL Windowed;
    gvk::SwapEffect SwapEffect;
    UINT Flags;
};

struct SwapChainDesc1
{
    UINT Width;
    UINT Height;
    gvk::Format Format;
    BOOL Stereo;
    gvk::SampleDesc SampleDesc;
    gvk::SwapChainUsage BufferUsage;
    UINT BufferCount;
    gvk::Scaling Scaling;
    gvk::SwapEffect SwapEffect;
    gvk::AlphaMode AlphaMode;
    UINT Flags;
};

struct SwapChainFullscreenDesc
{
    gvk::Rational RefreshRate;
    gvk::ModeScanlineOrder ScanlineOrdering;
    gvk::ModeScaling Scaling;
    BOOL Windowed;
};

// The subresource index of a mip level of an array slice.
constexpr UINT CalcSubresource(UINT mip, UINT slice, UINT mipLevels) { return mip + slice * mipLevels; }
} // namespace gvk
