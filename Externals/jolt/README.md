# Jolt Physics 5.7.0 (vendored subset)

The solver of `src/xrPhysics/Solver`: rigid bodies, their shapes, contacts and joints
(`docs/dead-air/ENGINE_ARCHITECTURE.md`, section 5).

| | |
| --- | --- |
| Version | 5.7.0 (tag `v5.7.0`, `cf16769bb0ede9c45d57d06068ff0689e9702f5c`), https://github.com/jrouwe/JoltPhysics |
| Licence | `LICENSE` (MIT) |

## What was taken

The library's own folder `Jolt/`, without changes: everything `RegisterTypes.cpp` and the headers of the solver reach.
Not taken: the compute interfaces with their shaders and the hair that needs them, the renderer (`DebugRenderer.h` alone,
which other headers name), the readers and writers of object streams, and the samples, tests and tools beside the
library.

## How it is built

- For any x64 processor: no instruction set above the compiler's own baseline is named (`JPH_USE_SSE4_1` and above stay
  undefined).
- `JPH_CROSS_PLATFORM_DETERMINISTIC`: one sequence of roundings under every compiler. On the baseline it costs nothing.
- `JPH_OBJECT_LAYER_BITS=32`: a body's layer holds its collision classes and its group.
- Its assertions in the Debug configuration alone; its profiler and its debug renderer in none.
- Memory comes from the engine and its jobs run on the engine's threads: `src/xrPhysics/Solver` hands both over.
