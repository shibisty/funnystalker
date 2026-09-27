# net242 (P2.1): мир физики на Jolt за интерфейсом ph::IWorld (JoltWorld.h).
add_library(xrPhysicsJolt STATIC
    JoltWorld.h
    JoltWorld.cpp
    LevelStatic.h # net243
    SourceMove.h # net248
    LevelStatic.cpp
)

target_include_directories(xrPhysicsJolt
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/Externals"
)

target_link_libraries(xrPhysicsJolt
    PUBLIC
    xrCore
    PRIVATE
    xrJolt
)

set_target_properties(xrPhysicsJolt PROPERTIES
    POSITION_INDEPENDENT_CODE ON # в составе xrPhysics.so
)
