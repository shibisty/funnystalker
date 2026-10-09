# net747 (U1, doc/ui_plan.md): QuickJS-ng 0.17.0 (MIT) - движок JS интерфейса, статически для xrUI.
# Исходники - qjs_sources CMake QuickJS-ng без quickjs-libc.
set(QJS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../quickjs-ng")

add_library(xrQuickJS STATIC
    "${QJS_ROOT}/dtoa.c"
    "${QJS_ROOT}/libregexp.c"
    "${QJS_ROOT}/libunicode.c"
    "${QJS_ROOT}/quickjs.c"
)

target_include_directories(xrQuickJS
    PUBLIC
    "${QJS_ROOT}"
)

target_compile_definitions(xrQuickJS
    PRIVATE
    QUICKJS_NG_BUILD
    _GNU_SOURCE
)

if (NOT MSVC)
    # числа JS: без -ffast-math движка
    target_compile_options(xrQuickJS PRIVATE -fno-fast-math -funsigned-char)
    target_link_libraries(xrQuickJS PRIVATE m)
endif()

set_target_properties(xrQuickJS PROPERTIES
    C_STANDARD 11
    POSITION_INDEPENDENT_CODE ON # в составе xrUI.so
)
