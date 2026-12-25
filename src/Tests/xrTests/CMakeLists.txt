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
    test_game_graph_extend.cpp # net1434: дополнение графа игры уровнями с диска
    test_core_strings.cpp # net1435: xrCore - строки-списки (xr_trims)
    test_core_ini.cpp # net1435: xrCore - CInifile из памяти
    test_core_streams.cpp # net1435: xrCore - CMemoryWriter, IReader, блоки
    test_core_compress.cpp # net1435: xrCore - сжатие (LZ, lzo, ppmd), crc32, strhash, xr_token
    test_core_fs.cpp # net1435: xrCore - CLocatorAPI на временной папке (только Windows)
    test_core_xml.cpp # net1435: xrCore - XMLDocument из строки, журнал (Msg/Log, подписчик)
    test_core_cdb.cpp # net1435: xrCore - CDB: модель, луч, ящик, сборщики граней
    test_engine_console.cpp # net1435: xrEngine - команды консоли и разбор строки команды
    test_engine_runtime.cpp # net1435: xrEngine - планировщик объектов, диспетчер камеры и эффекторы
    test_engine_events.cpp # net1435: xrEngine - подписчики кадра (MessageRegistry), события ядра (CEventAPI)
    test_engine_input.cpp # net1435: xrEngine - таблицы действий и клавиш, привязки, FrameProfile
    test_ai_game_graph.cpp # net1435: xrAICore - CGameGraph из потока, дополненный граф, CGraphAbstract
    test_ai_level_graph.cpp # net1435: xrAICore - CLevelGraph (только Windows: нужна xrAICore.dll)
    test_ai_path_search.cpp # net1435: xrAICore - CGraphEngine по сетке уровня и графу игры (только Windows)
    test_ai_patrol.cpp # net1435: xrAICore - патрульные пути: точка, путь, хранилище (только Windows)
    test_ai_solver.cpp # net1435: xrAICore - планировщик действий CProblemSolver (только Windows)
    test_game_player.cpp # net1435: xrGame - формат профиля игрока, точка появления, правило погоды под SDK
    test_game_utils.cpp # net1435: xrGame - календарь игрового времени, дерево квадрантов, кольцевое хранилище
    test_game_tables.cpp # net1435: xrGame - списки имён и таблицы из ltx (группировки, отношения), сравнение положений
    test_render_ng.cpp # net1435: xrRenderNG - сетка кластеров света: срезы, AABB, лампа против кластера
    test_render_smap.cpp # net1435: xrRender - раскладка карт теней ламп по атласу (SMAP_Allocator)
    test_ui_screen.cpp # net1437: xrUI - блюпринты экранов: разбор описаний, реестр, права экрана
    test_library_world.cpp # mm1 (LW1, doc/library_plan.md): библиотека мувимейкера - архивы rawdata<N>.zstd, файлы мира
    test_library_stream.cpp # mm3 (LW2): поток мира библиотеки - отбор ячеек, уровней и команд кадра, сверка с редактором
    test_library_owner.cpp # mm4 (LW3a): владелец потока - задания на чтение, место в буферах, вытеснение, бюджет треугольников
    test_library_runtime.cpp # mm5 (LW3b): мир в работе - поиск библиотеки и миров, рабочие потоки, приём по времени кадра
    test_library_render.cpp # mm5 (LW3c): мир в рендере - команды lw_*, кадр, строки состояния
    test_library_texture.cpp # mm9 (LW3e): текстуры мира для рендера - блоки BC1 / BC3 / BC7, уровни, массивы слоёв
    test_library_ground.cpp # mm12 (LW5): земля мира - сетка плиток, сетка плитки, плитки у владельца потока и в кадре
    ../../Engine/Render/xrRender/dg/dg_library.cpp # mm5: модуль рендера без заголовков движка - собирается и в тесты
    ../../../Externals/zstd/zstddeclib.c # mm1: распаковщик Zstandard одним файлом (нужен LibraryArchive.hpp)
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

# mm1: распаковщик Zstandard - сторонний код на C, без предупреждений.
set_source_files_properties(../../../Externals/zstd/zstddeclib.c PROPERTIES
    COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/W0,-w>"
)

add_test(NAME xrTests COMMAND xrTests)
