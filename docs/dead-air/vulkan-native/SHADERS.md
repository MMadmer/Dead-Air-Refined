# Shaders of the Vulkan-native renderer

The shader front of the renderer (`src/Layers/Vulkan/Shader`, library `xrVulkanShader`, namespace `gvk::shader`) and
the converter of the shipped pack (`tools/vulkan_native/pack_convert`). The architecture is section 6 of
`ARCHITECTURE.md`; this document is the contract those two keep.

## 1. What the render code takes from the reflection

Today every fact below comes from `ID3D12ShaderReflection` over the DXIL twin of the first container. In the new
renderer each comes from `gvk::shader::Reflection`, read from the SPIR-V alone (`Reflect`) or stored in container v2.

| Caller | Call (Direct3D) | Fact | Where `Reflection` gives it |
|---|---|---|---|
| `R_constant_table::parse` (dx11r_constants.cpp) | `GetDesc` | `ConstantBuffers`, `BoundResources` | `cbuffers.size()`, `resources.size()` |
| same | `GetConstantBufferByIndex` -> `GetDesc` | `Name`, `Type` (CBUFFER / TBUFFER only), `Variables`, `Size` | `ConstantBuffer::name`; the kind of `resources[resource]` (`ConstantBuffer` / `TextureBuffer`); the members whose `parent` is -1; `size` (rounded up to 16) |
| same | `GetResourceBindingDescByName(name)` | `BindPoint`: the slot of a constant buffer | `ConstantBuffer::reg` |
| `parseConstants` | per variable `GetDesc`, `GetType()->GetDesc` | `Name`, `StartOffset`; `Type` (FLOAT / BOOL / INT, else fatal), `Class` (SCALAR / VECTOR / MATRIX_ROWS; MATRIX_COLUMNS and STRUCT fatal), `Rows`, `Columns` | `Member::name`, `offset`, `type`, `cls`, `rows`, `columns` |
| `parseResources` | `GetResourceBindingDesc(i)` | `Type` (TEXTURE, SAMPLER, UAV_RWTYPED only), `BindCount` (must be 1), `BindPoint`, `Name` | `Resource::kind` / `cls`, `count`, `reg`, `name` |
| `dx11ConstantBuffer` ctor (dx11ConstantBuffer.cpp) | buffer and variable descriptions | `Name`, `Type`, `Size`, `Variables`; per variable `Name`, `StartOffset` and its type's `Class`, `Type`, `Rows`, `Columns`, `Elements`, `Members` - the members CRC of `Similar` | `ConstantBuffer` and every `Member` (`elements`, `members` as well) |
| `CRender::shader_compile` VS path (r4_shaders.cpp) | `GetDesc().InputParameters`, `GetInputParameterDesc` | `SemanticName`, `SystemValueType`: `position_only` | `Reflection::inputs` (`semantic`, `systemValue`) |
| same, `_CreateInputSignature` -> `vk_device.cpp CreateInputLayout` | `D3DGetInputSignatureBlob` (ISG1) | element name, index, system value, register | `Reflection::inputs`: `semantic`, `index`, `systemValue`, `location` |
| `da_dxc_binding_table` (da_dxc.cpp) | `GetResourceBindingDesc` | `Name`, `Space`, `BindCount`, `Type` -> class, `BindPoint` | `Resource::name`, `set`, `count`, `cls`, `reg` |

Members are listed depth first with dotted names and absolute offsets; `parent` is the index of the enclosing member,
-1 at the top level. A member's `size` is the bytes its last element ends at, as Direct3D counts them.

Two facts read differently on purpose, and the render code takes them as they are read:

- **`bool` in a constant buffer reads as `uint`.** SPIR-V has no 32-bit bool in a buffer; DXC stores it as `uint`.
  `parseConstants` treats BOOL and INT alike (4 bytes, set with an integer).
- **`min16float` reads as `float`** with `RelaxedPrecision`; the layout is a float's in both.

## 2. Registers and bindings

One descriptor set per stage; inside it a binding range per register class (`gvk_shader.h`):

| Class | Base | Registers |
|---|---|---|
| constant buffer `b` | 0 | 14 |
| texture `t` (SRV, typed and raw buffers, acceleration structures) | 16 | 32 |
| sampler `s` | 48 | 16 |
| UAV `u` | 64 | 8 |
| counter of `u<n>` | 72 + n | 8 |
| no class (a converted resource its DXIL twin had not) | 96 upward | - |

**binding = class base + register**, with no renumbering at run time (`BindingBase`, `RegisterLimit`). The register
is the one the Direct3D compiler gives the resource under the engine's arguments (`-flegacy-resource-reservation`):

1. A register named in the source (`register(t3)`) is that register, and stays taken even when the shader never
   reads the resource.
2. Every other resource the shader reads takes the lowest free register of its class, in the order of declaration;
   the global constant buffer `$Globals` comes first among constant buffers.
3. A resource the shader never reads and that names no register gets none, and is not in the module.
4. A UAV's counter (`counter.var.<uav>`) sits at 72 + the UAV's register; its reflection names the UAV and carries
   the UAV's register.
5. The 4-wide view of a raw buffer (da_raw_buffer.h under `GRIZZLY_SPIRV`) declares no register: `<name>_v4` takes
   the register of `<name>`. The two are one descriptor; the reflection marks the second with `aliasOf`.
6. Spaces other than 0 are not shifted: the set is the space, the binding the register. The bindless arrays of the
   ray tracing sources (`rt_common.hlsli`) are `[[vk::binding(n, 7)]]` and stay at set 7.

The descriptor set of space 0 in a module is 0 as compiled; the renderer patches it to the stage's set when it
creates the module (`Resource::setWord`). `bindingWord` and `Signature::locationWord` give the word of the literal
for such patches.

**How the compile gets there** (`gvk_shader_compile.cpp`, `spirv::AssignRegisters` in `gvk_spirv_reflect.cpp`). DXC's
own choice for a resource without a register follows no class order (`-fvk-auto-shift-bindings` gives `$Globals`
binding 3 where Direct3D gives b0, and can put a texture into the sampler range), so the compile does not use it.
Each class is shifted far apart (b 1000, t 2000, s 3000, u 4000): a register named in the source arrives as shift +
register, a resource without one as DXC's small binding. `-fspv-preserve-bindings` keeps the unread resources so their
named registers can be reserved. `AssignRegisters` then applies rules 1 to 5, writes every binding and removes the
unread resource variables with their names, decorations and places in the entry point's interface.

The proof is `pack_convert --prove-compile` (13 shaders of every stage) and `--prove-all` (every source of the shader
tree), section 6.

## 3. The reflection from SPIR-V

`Reflect(words, count, out, error)` reads one module in one pass over its instructions; nothing is compiled.

- **Names.** DXC's conventions: `type.<HLSL type>.<element>` for buffer types (`type.StructuredBuffer.`,
  `type.RWStructuredBuffer.`, `type.ByteAddressBuffer`, `type.RWByteAddressBuffer`, `type.AppendStructuredBuffer.`,
  `type.ConsumeStructuredBuffer.`, `type.ACSBuffer.counter`), `counter.var.<uav>` for counters,
  `in.var.<SEMANTIC><n>` / `out.var.<SEMANTIC><n>` for stage variables.
- **Resources.** A sampler is `s`; an image is `t`, or `u` when it is a storage image; dimension 5 is a typed buffer.
  A `Uniform` + `Block` struct is a constant buffer; a `StorageBuffer` struct is classed by its type name, else a
  struct without a runtime array is a `tbuffer`, an all-`NonWritable` one a structured buffer, the rest RW. The stride
  is the runtime array's `ArrayStride`. A combined image sampler is refused (Direct3D has no register for it).
- **Members.** HLSL `floatRxC` is `OpTypeMatrix` of R columns of `vecC`; with `-Zpr` that is `MatrixRows`, R rows and
  C columns, size `(R-1)*16 + C*4`. A `RowMajor` decoration (an HLSL `column_major` matrix) is `MatrixColumns`.
  Arrays multiply out with the outer `ArrayStride`; a struct's `columns` is the sum of its members'.
- **Stage inputs and outputs** by semantic and index, the system value (`D3D_NAME` numbers; values with no signature
  element, like `SV_DispatchThreadID`, from 1000 up), location and the number of locations, components, type,
  `patch` (hull outputs, domain inputs), `perPrimitive`. Per-vertex arrays of hull, domain and geometry inputs and of
  hull and mesh outputs are stripped. An input the shader never reads is not in the module (DXIL keeps it).
- **Compute group size**, push constant bytes, `sampleShading`, `depthReplacing`, the capabilities and extensions.
- **Abilities** (`Ability`, `AbilityOf`): every capability the module declares maps to what it asks of the device -
  0 for one every Vulkan 1.3 device has, a named bit for an optional feature (geometry, tessellation, 16-bit types,
  `NonUniformIndexing`, `BufferAddress`, `RayQuery`, ...), `AbilityUnknown` for one the list does not name. The device
  check compares `abilities` with what the device offers.

## 4. The compile

`LoadCompiler(folder, reason)` loads `dxcompiler.dll` by absolute path (the executable's folder by default) on the
first compile; `CompilerVersion()` names it. `Compile(request, result)` takes the source, its name, the entry, the
target, the defines, the flags (`CompileDebugInfo` -Zi, `Compile16BitTypes` -enable-16bit-types,
`CompileWarningsAsErrors` -WX, `CompileSkipOptimization` -Od, `CompileOptimizeMore` -O3, `CompilePreprocessOnly` -P),
the HLSL version (2018 unless the request says otherwise), extra arguments and an include callback that resolves
names as the engine does. Instances are per thread. The fixed arguments (`CompileArguments`):

```
-spirv  -fspv-target-env=vulkan1.3
-fvk-use-dx-layout
-fvk-support-nonzero-base-vertex  -fvk-support-nonzero-base-instance
-fvk-use-dx-position-w
-fspv-preserve-bindings
-fvk-b-shift 1000 0  -fvk-t-shift 2000 0  -fvk-s-shift 3000 0  -fvk-u-shift 4000 0
-Zpr
-D GRIZZLY_SPIRV=1
-Wno-vk-ignored-features  -Wno-vk-emulated-features
-fspv-use-unknown-image-format
```

A compile that fails on `OpImageTexelPointer` (an image atomic needs its format in the module) is compiled once more
without `-fspv-use-unknown-image-format`, as the present layer does. No DXIL is produced and `dxil.dll` is not needed.

## 5. Container v2

Little-endian 32-bit words. `WriteContainer(reflection, spirv, words, out)`, `ReadContainer(data, size, view, error)`,
`IsContainer(data, size)`.

| Offset | Field |
|---|---|
| 0 | magic `GZV2` (0x32565A47) |
| 4 | version 2 |
| 8 | header bytes (48) |
| 12 | total bytes |
| 16 | stage (`Stage`) |
| 20, 24 | entry offset (48), entry bytes (with its terminator) |
| 28, 32 | reflection offset (the entry padded to 4), reflection bytes |
| 36, 40 | SPIR-V offset (right after the reflection), SPIR-V bytes |
| 44 | checksum: FNV-1a over the header with this field as zero, then every byte after the header |

The reflection block: group size x3, push constant bytes, abilities low and high, flags (1 sample shading, 2 depth
replacing), the capabilities (count, words), the extensions (count, strings), then counted records - resources (name;
class, kind, dimension and descriptor packed into one word; sampled type, set, binding, register, count, stride,
alias, binding word, set word), constant buffers (name, register, set, binding, size, resource index, then its members:
name, offset, size, class and type packed, rows, columns, elements, members, parent), inputs and outputs (semantic,
index, system value, location, locations, components, type, built-in, location word, flags: 1 patch, 2 per-primitive).
A string is its length and its bytes padded to 4.

`ReadContainer` reads it in one bounds-checked pass and refuses a container whose sections do not fit it, whose
checksum does not match, whose stage, enum values or indices (alias, resource, parent, the words of the SPIR-V) are
out of range, whose block does not end exactly where the SPIR-V starts, or whose stage and entry are not the ones the
module's own `OpEntryPoint` states. Every converted file of the pack reads; every truncation, every single changed
byte and every header field changed with a valid checksum is refused.

The pack keeps its cache file around the container: `DXL1`, the source CRC, the object size, a reflection size of 0,
CRC-32 (zlib) of the object, the object (container v2). The paths stay those of the present pack
(`gamedata\shaders_cache_pack\r6_spirv\<device class>\...`).

## 6. The converter and the gates

```
pack_convert --in <pack> (--out <folder> | --check-only) [--jobs <n>] [--dxc <folder>] [--list]
pack_convert (--prove-compile | --prove-all) <shader root> [--dxc <folder>]
```

Built stand-alone: `cmake -S tools/vulkan_native/pack_convert -B <scratch> -G "Visual Studio 18 2026" -A x64`, then
`cmake --build <scratch> --config Release`; it builds `xrVulkanShader` beside it and copies `dxcompiler.dll` from
`Externals/dxc/bin/x64`.

Per file the converter reads the cache file and the first container, gives the SPIR-V the bindings the layer gave it
(`Renumber`, PrepareSpirv's rule from the container's register table), reflects it with the library and compares that
with the DXIL twin's reflection through DXC's reflection interface. Without `--check-only` it writes container v2 to
the same relative path under `--out` and reads it back. Nothing is compiled. The exit code is 0 when no difference
is unexplained and nothing failed.

The classes of difference that are properties of the old path, with their counts over the shipped pack (782 shaders)
and a copy of the live cache (430):

| Class | Pack | Cache | Why |
|---|---|---|---|
| input never read (DXIL keeps it, SPIR-V drops it) | 522 | 234 | DXIL's signature keeps an input with an empty read mask; SPIR-V removes it. Vulkan ignores vertex attributes no input takes. |
| input patch constant the domain shader never loads | 10 | 15 | A domain shader's patch-constant table carries the hull's write mask, not a read mask; the elements are never loaded (`dx.op.loadPatchConstant` names none of them). |
| resource the SPIR-V reads by device address | 3 | 47 | The ray tracing sources read the Direct3D path's tables of space 3 through buffer addresses under `GRIZZLY_SPIRV`. |
| bindless array: space 100 + n is set 7, binding n | 2 | 20 | `rt_common.hlsli` declares the bindless arrays in spaces 100 and 101 for Direct3D and at set 7 for Vulkan. |

Everything else - every resource's class, register, kind, dimension, element type, stride and array size, every
constant buffer's register and size, every member's name, offset, size, class, type, rows, columns and elements,
every signature element's system value, components and type, the group size - is the same for all of them.

The proofs compare the library's compile with the DXIL twin by the same classes, plus one the pack does not show:
**raw buffer read only through its 4-wide view** - da_raw_buffer.h under `GRIZZLY_SPIRV` makes the shader read
`<name>_v4` (at `<name>`'s register) where the Direct3D source reads `<name>`; it is explained only when the view sits
at the buffer's register.

`--prove-compile` compiles 13 shaders of every stage (vs, ps, cs, ms, as, hs, ds) three ways: DXIL (the register
table), the first container's SPIR-V renumbered as the layer did, and the library's `Compile`; it compares every
resource's binding by name and requires binding = class base + register. `--prove-all` does the same for every
source of a stage under the root that the proof's macros compile. The root is a full shader tree: the game's archives
hold the r3 sources the repository's compatibility folder overlays (`common.h` among them).
