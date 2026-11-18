# net185 (R0, doc/refactor_mp.md §6): модульные тесты (doctest). ctest их и
# запускает: cmake --build . && ctest --output-on-failure
add_executable(xrTests
    main.cpp
    tests.h
    test_net_packet.cpp
    test_player_context.cpp
    test_shared_str.cpp
    test_threading.cpp # net771 (E3-E6)
    test_sound_params.cpp
    test_sound_formats.cpp
    ../../Engine/Sound/xrSound/SoundRender_Miniaudio.cpp
    test_sound_mixer.cpp
    test_frame_census.cpp
    test_skeleton.cpp # net233: скелет без рендера (xrAnimation)
    test_null_models.cpp # net358: модели null-рендера
    ../../Engine/Render/xrRenderNull/NullModels.cpp
    test_physics_jolt.cpp # net242: мир Jolt (xrPhysicsJolt)
    test_sound_probe.cpp
    test_sound_reverb.cpp
    test_world.cpp # net370: модель мира
    test_fire.cpp # net411: модель горения (F7)
    test_noise.cpp # net547: процедурный шум (3.13)
    test_compute.cpp # net1366 (C1): xrCompute, ЦП-эталон
    test_compute_dispatch.cpp # net1370 (C4): диспетчер xrCompute
    test_priority_flood.cpp # net1371: заполнение впадин и сток для карты земли
    test_celestial.cpp # net551: солнце и луна
    test_render_logic.cpp # net420: логика рендера без устройства (RT1)
    test_assets.cpp # net378: конвейер ресурсов (прокси статики)
    test_ui_rml.cpp # net747 (U1): RmlUi + QuickJS-ng без отрисовки
    ../../Engine/Sound/xrSound/SoundRender_Reverb.cpp
    ../../Engine/Sound/xrSound/SoundRender_Echo.cpp
    ../../Engine/Sound/xrSound/SoundRender_Mixer.cpp
    test_mp_core.cpp
    test_protocol.cpp
    test_intent_rules.cpp
    test_pda.cpp
    test_diag.cpp
    test_world_sound.cpp
    test_net_rights.cpp
    test_sdk_preview.cpp # net1403: xrPreview (просмотр моделей SDK)
    ../../Apps/xrPreview/ogf.cpp
    ../../Apps/xrPreview/xrPreview.cpp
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
    xrAssets # net378
    xrRmlUi # net747 (U1)
    xrQuickJS
    xrFreeType
    Threads::Threads
    ${CMAKE_DL_LIBS}
)

# net421 (RT2): устройство WARP + Diligent - только Windows
if (WIN32)
    target_sources(xrTests PRIVATE test_render_device.cpp ../../Engine/Render/xrRender/dg/dg_buffers.cpp ../../Engine/Render/xrRender/dg/dg_textures.cpp) # net422/424: + реестры буферов и текстур DG
    target_sources(xrTests PRIVATE test_gpu_compute.cpp ../../Engine/xrCompute/gpu/GpuCompute.cpp) # net1369 (C2): GPU-путь xrCompute на WARP
    target_link_libraries(xrTests PRIVATE xrDiligent)
endif()

# Заголовки xrGame/mp - со строгими флагами каталога mp/ (см. xrGame/CMakeLists.txt).
set_source_files_properties(test_mp_core.cpp test_protocol.cpp test_intent_rules.cpp test_pda.cpp test_diag.cpp test_world_sound.cpp PROPERTIES COMPILE_OPTIONS "${XRAY_MP_STRICT_OPTIONS}")

# net200: реализация miniaudio - сторонний код, без предупреждений.
set_source_files_properties(../../Engine/Sound/xrSound/SoundRender_Miniaudio.cpp PROPERTIES
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>"
)

add_test(NAME xrTests COMMAND xrTests)
