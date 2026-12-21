# Four-wide math of the Vulkan renderer

Card M0 of `PLAN.md`. `src/Layers/Vulkan/Core/gvk_simd.h` offers, in `gvk::simd`, the DirectXMath types and
functions that the renderer used, with the same conventions and the same results: row vectors, row-major matrices,
left-handed projections, the same handling of w and the same order of every floating point operation. The header
includes `<immintrin.h>`, `<cstddef>` and `<cstdint>` only.

## 1. The naming rule

1. The prefix `XM` goes. The prefixes of a parameter class go with it: `FXMVECTOR` becomes `Vec4Arg`, `FXMMATRIX`
   becomes `Mat4Arg` (the by-value parameter types of the vector-call convention).
2. Types: `XMVECTOR` is `Vec4`, `XMMATRIX` is `Mat4`, `XMFLOAT2/3/4/4X4` are `Float2/3/4/4x4`, `PackedVector::HALF` is `Half`.
3. The words `Vector` and `Matrix` of a function name go, because the argument types say it; a dimension digit
   that stood after `Vector` moves to the end: `XMVector3Cross` is `Cross3`, `XMVector2Length` is `Length2`,
   `XMVectorAdd` is `Add`, `XMMatrixInverse` is `Inverse`. Arithmetic is short: `Subtract` is `Sub`,
   `Multiply` is `Mul`, `Divide` is `Div`, and the vector and the matrix form of `Mul` are overloads.
4. `XMLoadFloatN` and `XMStoreFloatN` keep their words: `LoadFloat3`, `StoreFloat4x4`.
5. `XMConvertFloatToHalf` is `FloatToHalf`; the stream form adds `Stream`.
6. The operators of `XMVECTOR` and of `XMMATRIX` stay operators. Those of `Vec4` (which is `__m128`, a type
   outside every namespace) are found only through a using-directive, as the DirectXMath ones were.
7. `DirectX::` and `PackedVector::` qualifiers become `gvk::simd::`.

## 2. What the nine files used

Before the fork DirectXMath was used by nine files of `xrRender`, `xrRender_R2`, `xrRenderPC_R4` and `xrRenderDX11` (the rest of the files that
the search of the card found used DirectXTex, the module system `XMS` or `XMMWORD`). No constant, no macro and no
`XMVECTORF32` was used: nothing of that sort is ported. Counts are the whole-word occurrences in the nine files.

| Identifier | Uses | Where (file: count) |
|---|---|---|
| `XMVECTOR` | 27 | r2_R_sun_support.h: 19, render_phase_sun_old.cpp: 5, r4_rendertarget_phase_cloud_map.cpp: 2, dx113DFluidRenderer.cpp: 1 |
| `FXMVECTOR` | 3 | r2_R_sun_support.h: 3 |
| `XMMATRIX` | 27 | render_phase_sun_old.cpp: 16, dx113DFluidRenderer.cpp: 8, r2_R_sun_support.h: 2, r__pixel_calculator.cpp: 1 |
| `FXMMATRIX` | 1 | r2_R_sun_support.h: 1 |
| `XMFLOAT2` | 7 | render_phase_sun_old.cpp: 5, r2_R_sun_support.h: 2 |
| `XMFLOAT3` | 24 | r2_R_sun_support.h: 13, render_phase_sun_old.cpp: 11 |
| `XMFLOAT4` | 4 | r2_R_sun_support.h: 2, render_phase_sun_old.cpp: 1, dx113DFluidRenderer.cpp: 1 |
| `XMFLOAT4X4` | 34 | render_phase_sun_old.cpp: 15, dx113DFluidRenderer.cpp: 7, r3_R_rain.cpp: 5, r2_R_sun_support.h: 3, render_phase_sun.cpp: 3, r__pixel_calculator.cpp: 1 |
| `HALF` | 2 | dx113DFluidRenderer.cpp: 2 |
| `XMLoadFloat2` | 2 | render_phase_sun_old.cpp: 2 |
| `XMLoadFloat3` | 3 | r2_R_sun_support.h: 2, render_phase_sun_old.cpp: 1 |
| `XMLoadFloat4` | 1 | r2_R_sun_support.h: 1 |
| `XMLoadFloat4x4` | 14 | render_phase_sun_old.cpp: 6, dx113DFluidRenderer.cpp: 4, r3_R_rain.cpp: 2, r2_R_sun_support.h: 1, render_phase_sun.cpp: 1 |
| `XMStoreFloat3` | 3 | r2_R_sun_support.h: 3 |
| `XMStoreFloat4` | 2 | r2_R_sun_support.h: 1, dx113DFluidRenderer.cpp: 1 |
| `XMStoreFloat4x4` | 18 | render_phase_sun_old.cpp: 8, r3_R_rain.cpp: 3, dx113DFluidRenderer.cpp: 3, render_phase_sun.cpp: 2, r2_R_sun_support.h: 1, r__pixel_calculator.cpp: 1 |
| `XMVectorSet` | 7 | r2_R_sun_support.h: 4, render_phase_sun_old.cpp: 2, dx113DFluidRenderer.cpp: 1 |
| `XMVectorGetX` | 7 | r2_R_sun_support.h: 5, render_phase_sun_old.cpp: 1, dx113DFluidRenderer.cpp: 1 |
| `XMVectorGetW` | 3 | r2_R_sun_support.h: 3 |
| `XMVectorSetW` | 1 | r4_rendertarget_phase_cloud_map.cpp: 1 |
| `XMVectorSplatW` | 1 | r4_rendertarget_phase_cloud_map.cpp: 1 |
| `XMVectorNegate` | 1 | render_phase_sun_old.cpp: 1 |
| `XMVectorAdd` | 0 | no direct use (see below) |
| `XMVectorSubtract` | 0 | no direct use (see below) |
| `XMVectorMultiply` | 0 | no direct use (see below) |
| `XMVectorDivide` | 0 | no direct use (see below) |
| `XMVectorScale` | 0 | no direct use (see below) |
| `XMVector3Dot` | 1 | r2_R_sun_support.h: 1 |
| `XMVector3Length` | 1 | dx113DFluidRenderer.cpp: 1 |
| `XMVector2Length` | 1 | render_phase_sun_old.cpp: 1 |
| `XMVector3Normalize` | 2 | r2_R_sun_support.h: 1, render_phase_sun_old.cpp: 1 |
| `XMVector3Cross` | 5 | r2_R_sun_support.h: 3, render_phase_sun_old.cpp: 2 |
| `XMPlaneDotCoord` | 2 | r2_R_sun_support.h: 2 |
| `XMPlaneDotNormal` | 2 | r2_R_sun_support.h: 2 |
| `XMVector3Transform` | 1 | dx113DFluidRenderer.cpp: 1 |
| `XMVector3TransformNormal` | 1 | render_phase_sun_old.cpp: 1 |
| `XMVector3TransformCoordStream` | 4 | render_phase_sun_old.cpp: 4 |
| `XMMatrixMultiply` | 12 | render_phase_sun_old.cpp: 11, r2_R_sun_support.h: 1 |
| `XMMatrixInverse` | 9 | render_phase_sun_old.cpp: 4, r3_R_rain.cpp: 2, dx113DFluidRenderer.cpp: 2, render_phase_sun.cpp: 1 |
| `XMMatrixTranspose` | 1 | render_phase_sun_old.cpp: 1 |
| `XMMatrixTranslation` | 2 | render_phase_sun_old.cpp: 1, dx113DFluidRenderer.cpp: 1 |
| `XMMatrixScaling` | 1 | dx113DFluidRenderer.cpp: 1 |
| `XMMatrixOrthographicOffCenterLH` | 6 | render_phase_sun_old.cpp: 3, render_phase_sun.cpp: 1, r3_R_rain.cpp: 1, r__pixel_calculator.cpp: 1 |
| `XMConvertFloatToHalf` | 6 | r4_water_field.cpp: 5, da_veg.cpp: 1 |
| `XMConvertFloatToHalfStream` | 1 | dx113DFluidRenderer.cpp: 1 |
| `XMVector4Dot` | 0 | no direct use (see below) |

Without a direct use, ported because the operators and the planes lean on them: `XMVectorAdd`, `XMVectorSubtract`,
`XMVectorMultiply`, `XMVectorDivide`, `XMVectorScale` (behind the `Vec4` operators) and `XMVector4Dot` (behind
`XMPlaneDotCoord`).

Operators used: the matrix product `XMMATRIX * XMMATRIX` (`dx113DFluidRenderer.cpp`), the vector `-` and the
vector `*` by a float (`r2_R_sun_support.h`, `render_phase_sun_old.cpp`); the constructor of `XMMATRIX` from sixteen
floats (8 uses); the member `XMMATRIX::r[4]`; the members `x y z w` and `_11` to `_44` of the float types and their
constructors from floats. All of them are in the header, with the other operators of the same families.

Total of direct uses of the listed identifiers: 250.

## 3. The instruction set

The engine's Release build has no `/arch:` and no `/fp:` switch (`cmake/XRay.Compiler.MSVC.cmake`): x64 SSE2,
precise floating point, so DirectXMath takes its `_XM_SSE_INTRINSICS_` path with `__vectorcall`. The header does
the same and follows the compiler's switches as DirectXMath does: with `__AVX__` the SSE4.1 forms (`_mm_dp_ps`,
`_mm_insert_ps`), with `__AVX2__` also fused multiply-add and the hardware half conversion, with `__F16C__` the
hardware half conversion. There is no other path.

## 4. The proof

Before DirectXMath left the repository with the DirectX renderers (1.7.0), `tools/vulkan_native/simd_check` (removed
with it) compared every function with DirectXMath (version 321 of `Externals/DirectXMath`),
for one million inputs per function with special values (zeros of both signs, infinities, NaNs, denormals, the
extremes, random bit patterns, wide exponents), in three builds: the engine's flags, `/arch:AVX`, `/arch:AVX2`.
Every result agrees bit for bit but for the payload and the sign of a NaN that comes out of an operation with two
NaN operands or with an invalid operation: which one is produced depends on the order of the operands of a
commutative instruction and on the form of a negation, both chosen by the compiler per function body. A lane that
is a NaN on both sides counts as equal; any other difference fails the check. `FloatToHalf` is also compared for all
2^32 floats.

## 5. The table of former names

One row per identifier, the old name and the new one; the first two lines are the header. Apply it to whole words.

| Old name | New name |
|---|---|
| XMVECTOR | Vec4 |
| FXMVECTOR | Vec4Arg |
| XMMATRIX | Mat4 |
| FXMMATRIX | Mat4Arg |
| XMFLOAT2 | Float2 |
| XMFLOAT3 | Float3 |
| XMFLOAT4 | Float4 |
| XMFLOAT4X4 | Float4x4 |
| HALF | Half |
| XMLoadFloat2 | LoadFloat2 |
| XMLoadFloat3 | LoadFloat3 |
| XMLoadFloat4 | LoadFloat4 |
| XMLoadFloat4x4 | LoadFloat4x4 |
| XMStoreFloat3 | StoreFloat3 |
| XMStoreFloat4 | StoreFloat4 |
| XMStoreFloat4x4 | StoreFloat4x4 |
| XMVectorSet | Set |
| XMVectorGetX | GetX |
| XMVectorGetW | GetW |
| XMVectorSetW | SetW |
| XMVectorSplatW | SplatW |
| XMVectorNegate | Negate |
| XMVectorAdd | Add |
| XMVectorSubtract | Sub |
| XMVectorMultiply | Mul |
| XMVectorDivide | Div |
| XMVectorScale | Scale |
| XMVector3Dot | Dot3 |
| XMVector3Length | Length3 |
| XMVector2Length | Length2 |
| XMVector3Normalize | Normalize3 |
| XMVector3Cross | Cross3 |
| XMPlaneDotCoord | PlaneDotCoord |
| XMPlaneDotNormal | PlaneDotNormal |
| XMVector3Transform | Transform3 |
| XMVector3TransformNormal | TransformNormal3 |
| XMVector3TransformCoordStream | TransformCoordStream3 |
| XMMatrixMultiply | Mul |
| XMMatrixInverse | Inverse |
| XMMatrixTranspose | Transpose |
| XMMatrixTranslation | Translation |
| XMMatrixScaling | Scaling |
| XMMatrixOrthographicOffCenterLH | OrthographicOffCenterLH |
| XMConvertFloatToHalf | FloatToHalf |
| XMConvertFloatToHalfStream | FloatToHalfStream |
| XMVector4Dot | Dot4 |
