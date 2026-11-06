add_library(xrEngine)

target_sources_grouped(
    TARGET xrEngine
    NAME "editor"
    FILES
    editor_base.cpp
    editor_base.h
    editor_base_input.cpp
    editor_helper.cpp
    editor_helper.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine"
    FILES
    Properties.h
    pure.cpp
    pure.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Console"
    FILES
    XR_IOConsole.cpp
    XR_IOConsole.h
    XR_IOConsole_callback.cpp
    XR_IOConsole_control.cpp
    XR_IOConsole_get.cpp
    XR_IOConsole_script.cpp
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Console\\commands"
    FILES
    xr_ioc_cmd.cpp
    xr_ioc_cmd.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Core"
    FILES
    Engine.cpp
    Engine.h
    EngineAPI.cpp
    EngineAPI.h
    IRenderResettable.h
    RenderReset.cpp
    EventAPI.cpp
    EventAPI.h
    mailSlot.cpp
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Noise"
    FILES
    perlin.cpp
    perlin.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\text_editor\\edit_actions"
    FILES
    edit_actions.cpp
    edit_actions.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\text_editor\\line_editor_control"
    FILES
    line_edit_control.cpp
    line_edit_control.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Animator"
    FILES
    ObjectAnimator.cpp
    ObjectAnimator.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Cameras"
    FILES
    CameraBase.cpp
    CameraBase.h
    CameraDefs.h
    CameraManager.cpp
    CameraManager.h
    Effector.cpp
    Effector.h
    EffectorPP.cpp
    EffectorPP.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Collision"
    FILES
    cf_dynamic_mesh.cpp
    cf_dynamic_mesh.h
    xr_collide_form.cpp
    xr_collide_form.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Debug"
    FILES
    ObjectDump.cpp
    ObjectDump.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Demo"
    FILES
    FDemoPlay.cpp
    FDemoPlay.h
    FDemoRecord.cpp
    FDemoRecord.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Environment"
    FILES
    Environment.cpp
    Environment.h
    Environment_editor.cpp
    Environment_misc.cpp
    Environment_render.cpp
    xrHemisphere.cpp
    xrHemisphere.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Environment\\Effects"
    FILES
    Rain.cpp
    Rain.h
    thunderbolt.cpp
    thunderbolt.h
    xr_efflensflare.cpp
    xr_efflensflare.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Feelers"
    FILES
    Feel_Sound.h
    Feel_Touch.cpp
    Feel_Touch.h
    Feel_Vision.cpp
    Feel_Vision.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\HUD"
    FILES
    CustomHUD.cpp
    CustomHUD.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Level"
    FILES
    IGame_Level.cpp
    IGame_Level.h
    IGame_Level_check_textures.cpp
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Level Controller"
    FILES
    xr_level_controller.cpp
    xr_level_controller.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Level Controller\\KeyBindings"
    FILES
    key_binding_registrator_script.cpp
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\Objects"
    FILES
    IGame_ObjectPool.cpp
    IGame_ObjectPool.h
    IGame_Persistent.cpp
    IGame_Persistent.h
    pure_relcase.cpp
    pure_relcase.h
    xr_object.h
    xr_object_list.cpp
    xr_object_list.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\StringTable"
    FILES
    StringTable/StringTable.cpp
    StringTable/StringTable.h
)

# net370 (W1, doc/world_plan.md): мир - условия в точке без рендера.
target_sources_grouped(
    TARGET xrEngine
    NAME "Engine\\Game API\\World"
    FILES
    world/World.cpp
    world/World.h
    world/WorldModel.h
    world/FireModel.h
    world/Celestial.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "General"
    FILES
    AccessibilityShortcuts.hpp
    defines.cpp
    defines.h
    embedded_resources_management.h
    mp_logging.h
    stdafx.cpp
    stdafx.h
    x_ray.cpp
    x_ray.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "General\\Profiler"
    FILES
    profiler.cpp
    profiler.h
    profiler_inline.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\Collidable"
    FILES
    ICollidable.cpp
    ICollidable.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\ILoadingScreen"
    FILES
    ILoadingScreen.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\Input"
    FILES
    IInputReceiver.cpp
    IInputReceiver.h
    xr_input.cpp
    xr_input.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\Physics"
    FILES
    IObjectPhysicsCollision.h
    IPHdebug.h
    IPhysicsGeometry.h
    IPhysicsShell.h
    phdebug.cpp
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\Render"
    FILES
    IRenderable.cpp
    IRenderable.h
    Render.cpp
    Render.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Interfaces\\Sheduler"
    FILES
    ISheduled.cpp
    ISheduled.h
    xrSheduler.cpp
    xrSheduler.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Execution & 3D"
    FILES
    device.cpp
    device.h
    Device_create.cpp
    Device_renderhost.cpp
    Device_renderconsole.cpp
    FrameProfile.cpp
    FrameProfile.h
    Device_destroy.cpp
    Device_imgui.cpp
    IUserInterface.h # net990 (U7.0): контракт интерфейса (реализация - xrUI/html/engine_link.cpp)
    Device_Initialize.cpp
    Device_mode.cpp
    Device_overdraw.cpp
    IPerformanceAlert.hpp
    PerformanceAlert.cpp
    PerformanceAlert.hpp
    RenderDocCapture.cpp
    RenderDocCapture.h
    StatGraph.cpp
    StatGraph.h
    Stats.cpp
    Stats.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Execution & 3D\\Shaders"
    FILES
    WaveForm.h
)


#target_sources_grouped(
#    TARGET xrEngine
#    NAME "Render\\Execution & 3D\\TextConsole"
#    FILES
#    Text_Console.cpp
#    Text_Console.h
#    Text_Console_WndProc.cpp
#)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Font output"
    FILES
    GameFont.cpp
    GameFont.h
    IGameFont.hpp
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Lighting"
    FILES
    LightAnimLibrary.cpp
    LightAnimLibrary.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Particle system"
    FILES
    PS_instance.cpp
    PS_instance.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Visibility"
    FILES
    ShadersExternalData.h
    vis_common.h
    vis_object_data.h
)

target_sources_grouped(
    TARGET xrEngine
    NAME "Render\\Visuals\\Skeleton"
    FILES
    EnnumerateVertices.h
)

# XXX: This is only used in utils, should be moved somewhere to utils
#target_sources_grouped(
#    TARGET xrEngine
#    NAME ""
#    FILES
#    xrLoadSurface.cpp
#)

target_sources(xrEngine
    PRIVATE
    ClientServer.txt
    "Effects description.txt"
    features.txt
    TODO.txt
)

target_include_directories(xrEngine
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals/imgui"
    "${CMAKE_SOURCE_DIR}/Externals/OpenAutomate/inc"
    "${CMAKE_SOURCE_DIR}/Externals" # net332: renderdoc/renderdoc_app.h
)

target_link_libraries(xrEngine
    PUBLIC
    PRIVATE
    xrResources # net911
    xrCore
    xrImGui
    Ogg::Ogg
    Theora::Theora
    SDL2::SDL2
    ${CMAKE_DL_LIBS} # net332: dlopen librenderdoc.so
)

target_compile_definitions(xrEngine
    PRIVATE
    ENGINE_BUILD
    PURE_DYNAMIC_CAST
)

set_target_properties(xrEngine PROPERTIES
    PREFIX ""
)

target_precompile_headers(xrEngine
    PRIVATE
    stdafx.h
)

if (BUILD_SHARED_LIBS)
    install(TARGETS xrEngine LIBRARY
        DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    )
endif()

# net1167 (F1b): CObjectSpace, xrXRC из xrCore/cdb
target_sources_grouped(TARGET xrEngine NAME "ObjectSpace" FILES xr_area.h xr_area.cpp xr_area_query.cpp xr_area_raypick.cpp xrXRC.h xrXRC.cpp)

# net1168 (F2): модули внутри xrEngine
target_sources_grouped(TARGET xrEngine NAME "animation" FILES animation/AnimationChannels.cpp animation/AnimationChannels.h animation/AnimationKeyCalculate.h api/render/KinematicAnimatedDefs.h api/render/KinematicsAddBoneTransform.hpp animation/OzzMotions.cpp animation/OzzMotions.h animation/SkeletonAnimated.cpp animation/SkeletonAnimated.h animation/SkeletonPose.cpp animation/SkeletonPose.h animation/stdafx.h animation/xrAnimation.h)
target_sources_grouped(TARGET xrEngine NAME "particles" FILES particles/noise.cpp particles/noise.h particles/particle_actions.cpp particles/particle_actions.h particles/particle_actions_collection.cpp particles/particle_actions_collection.h particles/particle_actions_collection_io.cpp particles/particle_core.cpp particles/particle_core.h particles/particle_effect.cpp particles/particle_effect.h particles/particle_manager.cpp particles/particle_manager.h particles/psystem.h particles/stdafx.h)
target_sources_grouped(TARGET xrEngine NAME "script" FILES script/BindingsDumper.cpp script/BindingsDumper.hpp script/Functor.hpp script/ScriptEngineScript.cpp script/ScriptEngineScript.hpp script/ScriptExportMacros.hpp script/ScriptExporter.cpp script/ScriptExporter.hpp script/mslotutils.h script/pch.hpp script/script_callStack.cpp script/script_callStack.hpp script/script_callback_ex.h script/script_debugger.cpp script/script_debugger.hpp script/script_debugger_messages.hpp script/script_debugger_threads.cpp script/script_debugger_threads.hpp script/script_engine.cpp script/script_engine.hpp script/script_lua_helper.cpp script/script_lua_helper.hpp script/script_process.cpp script/script_process.hpp script/script_profiler.cpp script/script_profiler.hpp script/script_profiler_portions.hpp script/script_space.hpp script/script_space_forward.hpp script/script_stack_tracker.cpp script/script_stack_tracker.hpp script/script_thread.cpp script/script_thread.hpp script/xrScriptEngine.cpp script/xrScriptEngine.hpp)
target_sources_grouped(TARGET xrEngine NAME "materials" FILES materials/GameMtlLib.cpp materials/GameMtlLib.h materials/GameMtlLib_Engine.cpp materials/stdafx.h)
target_include_directories(xrEngine PRIVATE ${CMAKE_SOURCE_DIR}/Externals/ozz-animation/include ${CMAKE_SOURCE_DIR}/Externals/sse2neon/include)
target_link_libraries(xrEngine PRIVATE ozz_animation ozz_base xrLuaFix)

# net1172 (F5.1): API встраивания и stdio-консоль
target_sources_grouped(TARGET xrEngine NAME "embed" FILES embed/embed.h embed/embed.cpp Stdio_Console.h Stdio_Console.cpp)

target_sources_grouped(TARGET xrEngine NAME "api/sound" FILES api/sound/Sound.h api/sound/SoundProbe.h) # net1175
