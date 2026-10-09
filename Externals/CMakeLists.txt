if (XRAY_USE_LUAJIT)
    add_subdirectory(LuaJIT-proj)
else()
    find_package(Lua51 REQUIRED)
endif()

add_subdirectory(luabind)
add_subdirectory(xrLuaFix)
add_subdirectory(OPCODE)

# Silence all warnings for external libraries
add_compile_options(${XRAY_DISABLE_WARNINGS})

add_subdirectory(imgui-proj)
add_subdirectory(ozz-proj) # net234: ozz-animation для xrAnimation
add_subdirectory(jolt-proj) # net242: Jolt Physics для xrPhysics
add_subdirectory(freetype-proj) # net747 (U1): FreeType для RmlUi
add_subdirectory(quickjs-proj) # net747 (U1): QuickJS-ng для xrUI
add_subdirectory(rmlui-proj) # net747 (U1): RmlUi для xrUI
if (WIN32)
    add_subdirectory(diligent-proj) # net419 (B4): Diligent (D3D11) для xrRender_DG
endif()

# net175 (I2): транспорт xrNetServer - GameNetworkingSockets, статически.
# На Windows (engine.sln) его собирает tools/deps/build_net2.cmd; здесь, если
# готовой сборки нет (Linux, macOS), - из подмодуля. Нужны protobuf и OpenSSL
# системы (Ubuntu: libprotobuf-dev protobuf-compiler libssl-dev).
find_package(GameNetworkingSockets CONFIG QUIET)
if (NOT TARGET GameNetworkingSockets::static)
    set(BUILD_STATIC_LIB ON CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIB OFF CACHE BOOL "" FORCE)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    set(USE_STEAMWEBRTC OFF CACHE BOOL "" FORCE)
    set(USE_CRYPTO "OpenSSL" CACHE STRING "" FORCE)
    add_subdirectory(GameNetworkingSockets EXCLUDE_FROM_ALL)
endif()

if (NOT TARGET xrLuabind)
    message(FATAL_ERROR
        "You probably have downloaded OpenXRay sources as ZIP archive, you can't do that. Use git to clone the repository.\n"
        "Read the build instructions: https://github.com/OpenXRay/xray-16/wiki"
    )
endif()
