# Shaders of the Vulkan-native renderer

The shader front of the renderer (`src/Layers/Vulkan/Shader`, library `xrVulkanShader`, namespace `gvk::shader`).
The architecture is section 6 of `ARCHITECTURE.md`; this document is the contract it keeps.

## 1. What the render code takes from the reflection

Every fact below comes from `gvk::shader::Reflection`, read from the SPIR-V alone (`Reflect`) or stored in container
v2. Before the fork they came from `ID3D12ShaderReflection` over a DXIL twin the first container carried.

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

### 1.1 Where a constant lies

The render code binds every constant by its name, in whichever buffer the reflection finds it. The game's shaders put
them where their rate is:

| Rate | Buffer | Set by |
|---|---|---|
| frame | `da_frame` (`shared\frame_constants.h`) | setups of the frame's rate, once an epoch in a context |
| view | `da_view` (the same file) | the view and the projection of the context, setups of the view's rate |
| pass | the shader's own uniforms (`$Globals`), `dynamic_light` | the pass, by hand |
| draw | `dynamic_transforms`, `shader_params`, the arrays of instances | the draw |

- `da_frame` and `da_view` have one layout in every shader, so they are one buffer of a context each: a pass that reads
  a member nobody has read this epoch adds it, every other pass finds it there. A member no code reads costs nothing.
- A header gives a member the name shaders know: `static const float4 da_fog = da_frame.da_fog;`, for an array or a
  matrix `#define da_ice_holes da_frame.da_ice_holes`.
- A new constant of the frame that several shaders read is a member of the block, a name in the header it belongs to and
  a setup (`R_frame_setup`) under that name. One that a single shader reads stays a uniform of the shader.
- A value a pass sets by hand is no member. The combine pass is the exception (`L_ambient`, `fog_color`): the setups give
  the members back at the next table.
- A mod's shader declares what it reads as a uniform or in a buffer of its own, under any of these names, and gets it.

## 2. Registers and bindings

One descriptor set per stage and one more that all the stages of a draw share; inside a stage's set a binding range per
register class (`gvk_shader.h`):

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

The sets of a graphics pipeline layout (`vk_layer.h`, `constant_sets.h`), seven at most:

| Set | Holds |
|---|---|
| 0 | the shared blocks: `da_view` at 0, `da_frame` at 1 |
| 1 to 5 | what the vertex, pixel, geometry, hull and domain shader binds; sets of absent stages past the last one are left out |
| 6 | the bindless arrays, for a pixel shader that reads them |

- Every graphics layout begins with the same set 0, so it stays bound from pipeline to pipeline and is bound again only
  when a block moves. A block is told by its name and by its layout: the first shader that names it says how it lies,
  and a shader with another layout of it (a mod's copy of the header) has it in the set of its stage.
- The shared blocks and as many buffers of the stages as the device allows
  (`maxDescriptorSetUniformBuffersDynamic`, 8 at least, `ShareDynamic`) take their offsets as the set is bound. The
  others of a stage, the last by register, have the offset in the descriptor: a new range is a new set.
- A dispatch has the set of its shader at 0, with all its buffers, and the bindless arrays at 1.

**How the compile gets there** (`gvk_shader_compile.cpp`, `spirv::AssignRegisters` in `gvk_spirv_reflect.cpp`). DXC's
own choice for a resource without a register follows no class order (`-fvk-auto-shift-bindings` gives `$Globals`
binding 3 where Direct3D gives b0, and can put a texture into the sampler range), so the compile does not use it.
Each class is shifted far apart (b 1000, t 2000, s 3000, u 4000): a register named in the source arrives as shift +
register, a resource without one as DXC's small binding. `-fspv-preserve-bindings` keeps the unread resources so their
named registers can be reserved. `AssignRegisters` then applies rules 1 to 5, writes every binding and removes the
unread resource variables with their names, decorations and places in the entry point's interface.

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
- **Members that are read.** `MarkReadMembers(words, count, reflection)` walks the function bodies and marks the
  top-level members an access chain goes into by a constant; a chain by a number nobody can tell, or any other use of
  the buffer's variable, marks all of them. The engine asks it when it makes a shader, for the constant table; the
  container does not store the answer.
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
target, the defines, the flags (`CompileDebugInfo` -Zi, `CompileWarningsAsErrors` -WX, `CompileSkipOptimization` -Od,
`CompileOptimizeMore` -O3, `CompilePreprocessOnly` -P), the HLSL version (2018 unless the request says otherwise;
`gvk_shader.h`'s language rule: 2021 when the source and every file it can include carry `#pragma hlsl 2021`, which the
game's own shaders do and a mod's need not; the same line says that a pixel shader writes the scene's light,
`../OUTPUT_TRANSFORM.md`), extra
arguments and an include callback that resolves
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
without `-fspv-use-unknown-image-format`. No DXIL is produced and `dxil.dll` is not needed.

`CompilePermutation(session, sources, permutation, container, messages)` (`gvk_shader_permutation.h`) is the compile
of the renderer and of the release's pack alike: a permutation is a source, its entry point, its target and its
macros, a session what all of them share (the shader model, the wave lanes, the flags), `Sources` the shader folder it
reads. It adds the `GRIZZLY_*` macros and the arguments of an engine shader or of a native pass.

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

## 6. Options, permutations and the pack

**One list.** `gvk_shader_options.inl` declares every macro a shader is compiled with: the constants, the player's
settings with their values, the console's switches, what a pass adds to files of its own, what a native pass is
compiled with, the properties of the graphics card, and the quality presets. The renderer takes its macros from it
(`AddConstants`, `AddOption`, `AddNumber`), so a value the list does not hold cannot be compiled by a setting;
`GrizzlyShaders` compiles the pack by it, and `tools/qa/shader_options.py` reads it, with the arguments of the compiler,
for `Check-DxcShaders.py` and `Check-ShaderLinkage.py`, which compile without a build. What those two make of it is held to
the library: `GrizzlyShaders list` prints the compiler's command for every permutation (`PermutationCommand`), and
`Check-ShaderCommands.py` fails on one the scripts would run otherwise. A macro a blender adds (`addShaderOption`) or a native pass defines gets its line there: the
linkage check fails on a pass whose shader reads a macro the list does not give it.

**What a release brings** (`DeclaredPermutations`): of an engine shader every quality preset, each of them with every
setting changed alone to each of its values, in every value of what its passes add and for every kind of graphics card;
of a native pass every value of its options for every kind of card. Only the options the source or a file it includes
names make permutations. A pixel shader that writes a display's colour is compiled, here as in the renderer, with the way
into the linear scene around it (`TakeIntoScene`, OUTPUT_TRANSFORM.md section 3): its key is of that text, in which the
file of the entry stands in the place of its `#include`. What a player composes of several changed settings is compiled on
his computer, once.

**The key** (`KeyOf`): the entry, the target, the flags and those macros the sources name (`name`), and the text of the
sources, the compiler's version and its arguments (`source`). A macro nothing reads is no part of it: a setting makes
anew the shaders that read it and no other. A name counts when it is written whole outside a comment, so a macro put
together with `##` is not seen - do not write one.

**The player's cache**: `appdata\shaders_cache_grizzly\r6_v3\<file>\<name>`, one file: `DXL2`, a zero word, `source` (64
bits), the container. An edited source has the same `name` and another `source`, so the file is written over, and the
cache does not grow with the edits.

**The pack**: `gamedata\shaders_cache_pack\r6\shaders.index` - the magic `GZSP`, the version, the count, then pairs of
a key (both halves digested) and a module, sorted by the key - and `modules\<digest>.gzv`, a container for all the
permutations that give the same bytes. Module 0 is a permutation that does not compile: the renderer refuses it at once
with one line in the log and never runs the compiler over it. A mod's shader has another `source`, so the pack never
answers for it. The renderer looks into the player's cache, then into the pack, then compiles; `-no_shader_pack` leaves
the pack out, and the line `[dxc] shaders:` of the log counts all three.

`tools/package/build_shader_pack.ps1` makes the pack: `GrizzlyShaders pack` compiles the list without a game, the QA
rig then runs the presets over it for the journal of pipelines (`VULKAN_RENDERER.md`), and a shader the game had to
compile meanwhile is a permutation the list lacks and fails the script. `GrizzlyShaders check` compiles nothing and
says whether a pack is of these shaders and this compiler; the installer's script refuses a release without such a one.
The suite `shaders` of `GrizzlyTests` holds the keys, the index and the declared set.
