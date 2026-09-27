# net231 (M1b.1): модуль скелета и анимации (doc/physics_plan.md §4.4)
add_library(xrAnimation)

target_sources_grouped(
    TARGET xrAnimation
    NAME "Kernel"
    FILES
    xrAnimation.h
    AnimationChannels.cpp
    AnimationChannels.h
    AnimationKeyCalculate.h
    KinematicAnimatedDefs.h
    KinematicsAddBoneTransform.hpp
    OzzMotions.cpp # net234 (M1.1): наборы движений в ozz
    OzzMotions.h
    SkeletonAnimated.cpp
    SkeletonAnimated.h
    SkeletonPose.cpp
    SkeletonPose.h
)

target_include_directories(xrAnimation
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrAnimation
    PUBLIC
    xrMiscMath

    PRIVATE
    xrCore
    xrOzz # net234: ozz-animation (Externals/ozz-proj)
)

target_compile_definitions(xrAnimation
    PRIVATE
    XRANIMATION_EXPORTS
)

set_target_properties(xrAnimation PROPERTIES
    PREFIX ""
)

target_precompile_headers(xrAnimation
    PRIVATE
    stdafx.h
)

if (BUILD_SHARED_LIBS)
    install(TARGETS xrAnimation LIBRARY
        DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    )
endif()
