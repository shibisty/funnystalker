# net378 (B3.1, doc/assets_plan.md): конвейер ресурсов - библиотека без движка и meshoptimizer.
add_library(xrAssets STATIC)

target_sources(xrAssets PRIVATE
    B3Format.h
    LevelSource.h
    LevelSource.cpp
    Proxy.h
    Proxy.cpp
    LevelB3.h
    LevelB3.cpp
)

# meshoptimizer (MIT, Externals/meshoptimizer) - сторонний код, без предупреждений.
file(GLOB XRAY_MESHOPTIMIZER_SOURCES "${CMAKE_SOURCE_DIR}/Externals/meshoptimizer/src/*.cpp")
target_sources(xrAssets PRIVATE ${XRAY_MESHOPTIMIZER_SOURCES})
set_source_files_properties(${XRAY_MESHOPTIMIZER_SOURCES} PROPERTIES
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>"
)

target_include_directories(xrAssets
    PUBLIC
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals"
)

set_target_properties(xrAssets PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

find_package(Threads REQUIRED)
target_link_libraries(xrAssets PUBLIC Threads::Threads)
