add_library(xrPhysics)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Kernel"
    FILES
    stdafx.cpp
    StdAfx.h
    xrPhysics.cpp
    xrPhysics.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics"
    FILES
    console_vars.cpp
    console_vars.h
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
    PhysicsCommon.h
    PhysicsExternalCommon.cpp
    PhysicsExternalCommon.h
    PhysicsContact.cpp # net237 (P1.1): контакт без типов ODE
    PhysicsContact.h
    PhysicsGeomData.h # net238 (P1.2): данные геометрии без ODE
    PhysicsGeomOps.cpp # net240 (P1.6): геометрия для игры без Geometry.h
    PhysicsGeomOps.h
    IPHCharacter.h # net240 (P1.6): персонаж для игры без ODE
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
    IPhysicsShellHolder.h
    PhysicsShell.cpp
    PhysicsShell.h
    PhysicsShellScript.cpp
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\BaseShell\\PhysicsShellAnimator"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\BodyEffectors"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\Breakable"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\CollideValidator"
    FILES
    ICollideValidator.h
    PHCollideValidator.cpp
    PHCollideValidator.h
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
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\Element\\Geom"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\Joint"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\MoveStorage"
    FILES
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
    NAME "Physics\\Base\\Objects\\PHIsland"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PHNet"
    FILES
    PHNetState.cpp
    PHNetState.h
    PHSynchronize.h
    ../../../Game/xrGame/entities/PHNetState.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PHObject"
    FILES
    PHObject.cpp
    PHObject.h
    PHUpdateObject.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PhyMove\\ActorCharacter"
    FILES
    PHActorCharacter.cpp
    PHActorCharacter.h
    PHActorCharacterInline.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PhyMove\\AICharacter"
    FILES
    PHAICharacter.cpp
    PHAICharacter.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\PhyMove\\BaseCharacter"
    FILES
    IColisiondamageInfo.h
    MovementBoxDynamicActivate.cpp
    MovementBoxDynamicActivate.h
    PHCharacter.cpp
    PHCharacter.h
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
    NAME "Physics\\Base\\Objects\\PhyMove\\SimpleCharacter"
    FILES
    ElevatorState.cpp
    ElevatorState.h
    IClimableObject.h
    IElevatorState.h
    PHSimpleCharacter.cpp
    PHSimpleCharacter.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\Shell"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\SplitedShell"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\StaticShell"
    FILES
    IPHStaticGeomShell.h
    PHStaticGeomShell.cpp
    PHStaticGeomShell.h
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
    NAME "Physics\\Base\\Objects\\utils\\Interpolation"
    FILES
    PHInterpolation.cpp
    PHInterpolation.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\utils\\Math"
    FILES
    CalculateTriangle.h
    PHOdeTypes.h # net743: ODE удалён
    aabb_tri.h
    MathUtils.cpp
    MathUtils.h
    matrix_utils.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Base\\Objects\\utils\\Storage"
    FILES
    BlockAllocator.h
    CycleConstStorage.h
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
    PHJoltProbe.cpp # net243
    PHJoltProbe.h
    PHJoltWorld.cpp # net244
    PHJoltWorld.h
    PHJoltShell.cpp # net245
    PHJoltShell.h
    jolt/JoltWorld.h # net1169: из xrPhysicsJolt
    jolt/JoltWorld.cpp
    jolt/LevelStatic.h
    jolt/LevelStatic.cpp
    jolt/SourceMove.h
    PHItemShell.h
    PHWorldScript.cpp
    Physics.cpp
    Physics.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Camera collision"
    FILES
    ActorCameraCollision.cpp
    ActorCameraCollision.h
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\colliders\\cyl"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\colliders\\RayMotions"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\colliders\\tri"
    FILES
)

target_sources_grouped(
    TARGET xrPhysics
    NAME "Physics\\Damage receiver"
    FILES
    collisiondamagereceiver.cpp
    icollisiondamagereceiver.h
)

target_include_directories(xrPhysics
    PUBLIC
    "${CMAKE_SOURCE_DIR}/Externals"

    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals/imgui"
)

target_link_libraries(xrPhysics
    PRIVATE
    xrCore
    xrEngine
    xrSound
    xrJolt # net1169: jolt/ внутри xrPhysics (был static lib xrPhysicsJolt)
)

target_compile_definitions(xrPhysics
    PRIVATE
    XRPHYSICS_EXPORTS
    PURE_DYNAMIC_CAST
)

set_target_properties(xrPhysics PROPERTIES
    PREFIX ""
)

target_precompile_headers(xrPhysics
    PRIVATE
    StdAfx.h
)

if (BUILD_SHARED_LIBS)
    install(TARGETS xrPhysics LIBRARY
        DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    )
endif()
