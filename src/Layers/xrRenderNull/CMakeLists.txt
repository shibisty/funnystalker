# net359 (B2.5, doc/render_plan.md): null-рендер - без устройства, окна и геометрии уровня
add_library(xrRender_Null)

target_sources(xrRender_Null PRIVATE
    NullModels.cpp
    NullModels.h
    stdafx.cpp
    stdafx.h
    xrRender_Null.cpp
)

target_include_directories(xrRender_Null
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/sdk/include"
    "${CMAKE_SOURCE_DIR}/Externals"
)

target_link_libraries(xrRender_Null
    PRIVATE
    xrCore
    xrAPI
    xrMiscMath
    xrCDB
    xrMaterialSystem
    xrAnimation
    xrImGui
)

target_compile_definitions(xrRender_Null
    PRIVATE
    XRRENDER_NULL_EXPORTS
    RENDER_NAMESPACE=render_null
)

set_target_properties(xrRender_Null PROPERTIES
    PREFIX ""
)

target_precompile_headers(xrRender_Null
    PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:stdafx.h>
)
set_source_files_properties(NullModels.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

if (BUILD_SHARED_LIBS)
    install(TARGETS xrRender_Null LIBRARY
        DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    )
endif()
