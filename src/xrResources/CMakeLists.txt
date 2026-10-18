# net911 (RS1, doc/resources_plan.md): единая точка доступа к ресурсам
add_library(xrResources)

target_sources_grouped(
    TARGET xrResources
    NAME "Kernel"
    FILES
    Resources.cpp
    Resources.h
)

target_include_directories(xrResources
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrResources
    PRIVATE
    xrCore
)

target_compile_definitions(xrResources
    PRIVATE
    XRRESOURCES_EXPORTS
)

set_target_properties(xrResources PROPERTIES
    PREFIX ""
)

target_precompile_headers(xrResources
    PRIVATE
    stdafx.h
)

if (BUILD_SHARED_LIBS)
    install(TARGETS xrResources LIBRARY
        DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    )
endif()
