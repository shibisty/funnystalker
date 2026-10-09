# net747 (U1, doc/ui_plan.md): новый интерфейс клиента - RmlUi + QuickJS-ng (+ FreeType), статически.
add_library(xrUI)

target_sources(xrUI
    PRIVATE
    xrUI.cpp
    xrUI.h
)

target_include_directories(xrUI
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrUI
    PRIVATE
    xrCore
    xrRmlUi
    xrQuickJS
    xrFreeType
)

target_compile_definitions(xrUI
    PRIVATE
    XRUI_EXPORTS
)

set_target_properties(xrUI PROPERTIES
    PREFIX ""
)

if (BUILD_SHARED_LIBS)
    install(TARGETS xrUI LIBRARY
        DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    )
endif()
