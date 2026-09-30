# net185 (R0, doc/refactor_mp.md §6): модульные тесты (doctest). ctest их и
# запускает: cmake --build . && ctest --output-on-failure
add_executable(xrTests
    main.cpp
    tests.h
    test_net_packet.cpp
    test_player_context.cpp
    test_shared_str.cpp
    test_sound_params.cpp
    test_sound_formats.cpp
    ../xrSound/SoundRender_Miniaudio.cpp
    test_sound_mixer.cpp
    test_frame_census.cpp
    test_skeleton.cpp # net233: скелет без рендера (xrAnimation)
    test_null_models.cpp # net358: модели null-рендера
    ../Layers/xrRenderNull/NullModels.cpp
    test_physics_jolt.cpp # net242: мир Jolt (xrPhysicsJolt)
    test_sound_probe.cpp
    test_sound_reverb.cpp
    test_world.cpp # net370: модель мира
    test_assets.cpp # net378: конвейер ресурсов (прокси статики)
    ../xrSound/SoundRender_Reverb.cpp
    ../xrSound/SoundRender_Echo.cpp
    ../xrSound/SoundRender_Mixer.cpp
    test_mp_core.cpp
    test_protocol.cpp
    test_intent_rules.cpp
    test_pda.cpp
    test_diag.cpp
    test_world_sound.cpp
)

target_include_directories(xrTests
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals"
)

find_package(Threads REQUIRED) # net201: устройство miniaudio в SoundRender_Miniaudio.cpp
target_link_libraries(xrTests
    PRIVATE
    xrCore
    xrAnimation # net233
    xrPhysicsJolt # net242
    xrMiscMath
    xrAssets # net378
    Threads::Threads
    ${CMAKE_DL_LIBS}
)

# Заголовки xrGame/mp - со строгими флагами каталога mp/ (см. xrGame/CMakeLists.txt).
set_source_files_properties(test_mp_core.cpp test_protocol.cpp test_intent_rules.cpp test_pda.cpp test_diag.cpp test_world_sound.cpp PROPERTIES COMPILE_OPTIONS "${XRAY_MP_STRICT_OPTIONS}")

# net200: реализация miniaudio - сторонний код, без предупреждений.
set_source_files_properties(../xrSound/SoundRender_Miniaudio.cpp PROPERTIES
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>"
)

add_test(NAME xrTests COMMAND xrTests)
