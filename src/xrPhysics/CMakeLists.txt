add_library(xrPhysics OBJECT)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Kernel"
    FILES
    stdafx.cpp
    StdAfx.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics"
    FILES
    console_vars.cpp
    console_vars.h
    ShellHit.cpp
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\ActivationBox"
    FILES
    IActivationShape.cpp
    IActivationShape.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base"
    FILES
    DamageSource.h
    ContactEvents.cpp
    ContactEvents.h
    PhysicsCommon.cpp
    PhysicsCommon.h
    PhysicsContact.h
    PhysicsExternalCommon.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Debug"
    FILES
    debug_output.cpp
    debug_output.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Impact"
    FILES
    PHImpact.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects"
    FILES
    PHDefs.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\BaseShell"
    FILES
    IPhysicsGeometry.h
    IPhysicsShell.h
    IPhysicsShellHolder.h
    PhysicsShell.cpp
    PhysicsShell.h
    PhysicsShellScript.cpp
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\BaseShell\\PhysicsShellAnimator"
    FILES
    PhysicsShellAnimator.cpp
    PhysicsShellAnimator.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\Breakable"
    FILES
    PHFracture.cpp
    PHFracture.h
    PHJointDestroyInfo.cpp
    PHJointDestroyInfo.h
    PHShellSplitter.cpp
    PHShellSplitter.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\CollideClasses"
    FILES
    CollideClasses.cpp
    CollideClasses.h
    ContactRules.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\Disabling"
    FILES
    DisablingParams.cpp
    DisablingParams.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\Element"
    FILES
    PHElement.cpp
    PHElement.h
    PHElementNetState.cpp
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\Element\\Geom"
    FILES
    PHElementShape.cpp
    PHElementShape.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\Joint"
    FILES
    PHJoint.cpp
    PHJoint.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PHCommander"
    FILES
    PHCommander.cpp
    PHCommander.h
    PHReqComparer.h
    PHScriptCall.cpp
    PHScriptCall.h
    PHSimpleCalls.cpp
    PHSimpleCalls.h
    PHSimpleCallsScript.cpp
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PHNet"
    FILES
    ../xrServerEntities/PHNetState.cpp
    ../xrServerEntities/PHNetState.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PHUpdateObject"
    FILES
    PHUpdateObject.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PhyMove\\Character"
    FILES
    IColisiondamageInfo.h
    PHCharacter.cpp
    PHCharacter.h
    PHCharacterCling.cpp
    PHCharacterContacts.cpp
    PHCharacterDamage.cpp
    PHCharacterDamage.h
    PHCharacterMotion.cpp
    PHCharacterRestrictors.cpp
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PhyMove\\Capture"
    FILES
    IPHCapture.h
    PHCapture.cpp
    PHCapture.h
    PHCaptureInit.cpp
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PhyMove\\Ladder"
    FILES
    ElevatorState.cpp
    ElevatorState.h
    IClimableObject.h
    IElevatorState.h
    PHLadder.cpp
    PHLadder.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\Shell"
    FILES
    PHShell.cpp
    PHShell.h
    PHShellActivate.cpp
    PHShellBuildJoint.h
    PHShellNetState.cpp
    PHVehicle.cpp
    PHVehicle.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\StaticShell"
    FILES
    IPHStaticGeomShell.h
    PHStaticGeomShell.cpp
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\utils"
    FILES
    phvalide.cpp
    phvalide.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\utils\\Math"
    FILES
    MathUtils.h
    matrix_utils.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\World"
    FILES
    IPHWorld.h
    params.cpp
    params.h
    PHItemList.h
    PHWorld.cpp
    PHWorld.h
    ph_ice.cpp
    ph_ice.h
    PHWorldScript.cpp
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Solver"
    FILES
    Solver/SolverBody.cpp
    Solver/SolverBody.h
    Solver/SolverContacts.cpp
    Solver/SolverContacts.h
    Solver/SolverInside.h
    Solver/SolverJobs.cpp
    Solver/SolverJobs.h
    Solver/SolverJoint.h
    Solver/SolverJoints.cpp
    Solver/SolverJoints.h
    Solver/SolverJolt.h
    Solver/SolverLayers.h
    Solver/SolverLevel.cpp
    Solver/SolverLevel.h
    Solver/SolverMaterial.h
    Solver/SolverPlace.cpp
    Solver/SolverRecord.h
    Solver/SolverRest.cpp
    Solver/SolverRest.h
    Solver/SolverShape.cpp
    Solver/SolverShape.h
    Solver/SolverTouch.h
    Solver/SolverVehicle.cpp
    Solver/SolverVehicle.h
    Solver/SolverWalker.cpp
    Solver/SolverWalker.h
    Solver/SolverWheel.cpp
    Solver/SolverWheel.h
    Solver/SolverWorld.cpp
    Solver/SolverWorld.h
)

# The headers of Jolt stay in the sources that include them and do not get into a batch.
set_source_files_properties(
    Solver/SolverContacts.cpp Solver/SolverJobs.cpp Solver/SolverJoints.cpp Solver/SolverLevel.cpp Solver/SolverPlace.cpp
    Solver/SolverShape.cpp Solver/SolverVehicle.cpp Solver/SolverWalker.cpp Solver/SolverWheel.cpp
    Solver/SolverWorld.cpp
    PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Damage receiver"
    FILES
    collisiondamagereceiver.cpp
    icollisiondamagereceiver.h
)

# The solver is this module's own: nobody else sees its headers.
target_include_directories(xrPhysics
    PRIVATE
    "${CMAKE_SOURCE_DIR}/Externals"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals/imgui"
)

target_link_libraries(xrPhysics
    PRIVATE
    xrJolt
    xrCore
    xrEngine
    xrMaterialSystem
    xrScriptEngine
    xrCDB
    xrSound
)

target_precompile_headers(xrPhysics
    PRIVATE
    StdAfx.h
)
