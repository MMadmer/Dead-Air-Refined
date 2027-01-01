add_library(xrEffects OBJECT)

target_sources_grouped(
    TARGET xrEffects
    NAME "Kernel"
    FILES
    "stdafx.h"
)

target_sources_grouped(
    TARGET xrEffects
    NAME "Card"
    FILES
    "Card/Keeper.cpp"
    "Card/Keeper.h"
    "Card/Kernel.cpp"
    "Card/Kernel.h"
    "Card/Kernels.cpp"
    "Card/Kernels.h"
    "Card/Ledger.h"
    "Card/Module.cpp"
    "Card/Module.h"
)

target_sources_grouped(
    TARGET xrEffects
    NAME "Classic"
    FILES
    "Classic/Definitions.cpp"
    "Classic/Definitions.h"
    "Classic/Fog.cpp"
    "Classic/Fog.h"
    "Classic/Written.cpp"
)

target_sources_grouped(
    TARGET xrEffects
    NAME "Compile"
    FILES
    "Compile/Builtins.cpp"
    "Compile/Builtins.h"
    "Compile/Compiler.cpp"
    "Compile/Compiler.h"
    "Compile/Library.cpp"
    "Compile/Library.h"
    "Compile/Records.cpp"
    "Compile/Samples.cpp"
    "Compile/Samples.h"
    "Compile/Script.cpp"
    "Compile/Script.h"
    "Compile/Store.cpp"
    "Compile/Store.h"
)

target_sources_grouped(
    TARGET xrEffects
    NAME "Effect"
    FILES
    "Effect/Effect.h"
    "Effect/Settings.cpp"
    "Effect/Silent.h"
)

target_sources_grouped(
    TARGET xrEffects
    NAME "Language"
    FILES
    "Language/Lexer.cpp"
    "Language/Lexer.h"
    "Language/Parser.cpp"
    "Language/Syntax.h"
)

target_sources_grouped(
    TARGET xrEffects
    NAME "Play"
    FILES
    "Play/Agents.cpp"
    "Play/Keep.cpp"
    "Play/Bank.cpp"
    "Play/Bank.h"
    "Play/Columns.h"
    "Play/Columns.kernels.cpp"
    "Play/Handle.h"
    "Play/Herd.cpp"
    "Play/Inspect.cpp"
    "Play/Inspect.h"
    "Play/Pace.h"
    "Play/Placement.cpp"
    "Play/Placement.h"
    "Play/Player.cpp"
    "Play/Player.h"
    "Play/Show.cpp"
    "Play/Show.h"
    "Play/Troupe.cpp"
    "Play/Troupe.h"
)

target_sources_grouped(
    TARGET xrEffects
    NAME "Program"
    FILES
    "Program/CellKernels.h"
    "Program/Cells.cpp"
    "Program/Cells.kernels.cpp"
    "Program/Functions.cpp"
    "Program/Functions.h"
    "Program/Graph.cpp"
    "Program/Graph.h"
    "Program/Grid.h"
    "Program/Op.h"
    "Program/Program.cpp"
    "Program/Program.h"
    "Program/Solid.cpp"
    "Program/Solid.h"
    "Program/Tables.cpp"
    "Program/Tables.h"
    "Program/World.h"
    "Program/Value.cpp"
    "Program/Value.h"
)

target_sources_grouped(
    TARGET xrEffects
    NAME "Run"
    FILES
    "Run/Assembler.h"
    "Run/Interpreter.h"
    "Run/Native.cpp"
    "Run/Native.h"
    "Run/Runner.cpp"
    "Run/Runner.h"
)

target_include_directories(xrEffects
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals"
)

target_link_libraries(xrEffects
    PRIVATE
    xrCore
)

xray_kernels(xrEffects TO_AVX2 Run/Interpreter.kernels.cpp Play/Columns.kernels.cpp Program/Cells.kernels.cpp)

target_precompile_headers(xrEffects
    PRIVATE
    stdafx.h
)
