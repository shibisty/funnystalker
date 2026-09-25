# net185 (R0, doc/refactor_mp.md §6): модульные тесты (doctest). ctest их и
# запускает: cmake --build . && ctest --output-on-failure
add_executable(xrTests
    main.cpp
    tests.h
    test_net_packet.cpp
    test_player_context.cpp
    test_shared_str.cpp
    test_mp_core.cpp
    test_protocol.cpp
    test_intent_rules.cpp
    test_pda.cpp
    test_diag.cpp
)

target_include_directories(xrTests
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals"
)

target_link_libraries(xrTests
    PRIVATE
    xrCore
)

# Заголовки xrGame/mp - со строгими флагами каталога mp/ (см. xrGame/CMakeLists.txt).
set_source_files_properties(test_mp_core.cpp test_protocol.cpp test_intent_rules.cpp test_pda.cpp test_diag.cpp PROPERTIES COMPILE_OPTIONS "${XRAY_MP_STRICT_OPTIONS}")

add_test(NAME xrTests COMMAND xrTests)
