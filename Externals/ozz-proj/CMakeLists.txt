# net234 (M1.1): ozz-animation 0.16.0 (MIT) для xrAnimation - статически, из
# ../ozz-animation (runtime + offline + base; инструменты, примеры и тесты ozz не нужны).
set(OZZ_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../ozz-animation")
file(GLOB_RECURSE OZZ_SOURCES CONFIGURE_DEPENDS "${OZZ_ROOT}/src/*.cc")

add_library(xrOzz STATIC ${OZZ_SOURCES})

target_include_directories(xrOzz
    PUBLIC
    "${OZZ_ROOT}/include"

    PRIVATE
    "${OZZ_ROOT}/src"
)

set_target_properties(xrOzz PROPERTIES
    POSITION_INDEPENDENT_CODE ON # в составе xrAnimation.so
)
