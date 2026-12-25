# The modules every program of the engine is linked from (the game, its counted twin, the tests), in the order their
# statics are built: what a module's constructors use stands before it.
set(XRAY_PROGRAM_MODULES
    xrCore
    xrAssets
    xrCDB
    xrMaterialSystem
    xrNav
    xrServices
    xrSound
    xrScriptEngine
    xrEngine
    xrParticles
    xrPhysics
    xrAICore
    xrUICore
    xrRenderBackend
    xrRenderScene
    xrRender
    xrGame
    xrContentSync
    xrNet
)
