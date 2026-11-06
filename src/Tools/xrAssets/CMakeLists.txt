# net378 (B3.1, doc/assets_plan.md): конвейер ресурсов - библиотека без движка и meshoptimizer.
add_library(xrAssets STATIC)

target_sources(xrAssets PRIVATE
    ../../Core/xrCore/common/B3Format.hpp
    LevelSource.h
    LevelSource.cpp
    Proxy.h
    Proxy.cpp
    LevelB3.h
    LevelB3.cpp
    TextureSource.h
    TextureSource.cpp
    TexturesB3.h
    TexturesB3.cpp
    LevelMaterials.h
    LevelMaterials.cpp
    MaterialOverrides.h
    MaterialOverrides.cpp
    ImageOut.h
    ImageOut.cpp
    ShadowMask.h
    ShadowMask.cpp
    OgfSource.h
    OgfSource.cpp
    MeshesB3.h
    MeshesB3.cpp
    Cluster.h
    Cluster.cpp
    Displace.h
    Displace.cpp
    Bake.h
    Bake.cpp
    VgFile.h
    VgFile.cpp
    VgPaged.h
    VgPaged.cpp
    ../../Core/xrCore/common/VgFormat.hpp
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
