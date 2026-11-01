add_library(xrNetServer)

# net175 (I2): настоящий транспорт (GNS через transport/) вместо заглушек
# empty/ - CMake-сборка теперь та же игра, что и engine.sln.
target_sources(xrNetServer PRIVATE
    ip_filter.cpp
    ip_filter.h
    NET_AuthCheck.cpp
    NET_AuthCheck.h
    NET_Client.cpp
    NET_Client.h
    NET_Common.cpp
    NET_Common.h
    NET_Rights.h
    NET_Compressor.cpp
    NET_Compressor.h
    NET_Log.cpp
    NET_Log.h
    NET_Messages.h
    NET_PlayersMonitor.h
    NET_Ports.h
    NET_Server.cpp
    NET_Server.h
    NET_Shared.h
    stdafx.cpp
    stdafx.h
    transport/transport.h
    transport/transport_gns.cpp
)

target_include_directories(xrNetServer
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
)

target_link_libraries(xrNetServer
    PRIVATE
    xrCore
    GameNetworkingSockets::static
)

target_compile_definitions(xrNetServer
    PRIVATE
    XR_NETSERVER_EXPORTS
    STEAMNETWORKINGSOCKETS_STATIC_LINK
)

set_target_properties(xrNetServer PROPERTIES
    PREFIX ""
)

target_precompile_headers(xrNetServer
    PRIVATE
    stdafx.h
)

# transport_gns.cpp не знает движок и собирается без stdafx.h (как в vcxproj:
# PrecompiledHeader NotUsing).
set_source_files_properties(transport/transport_gns.cpp PROPERTIES
    SKIP_PRECOMPILE_HEADERS ON
)

if (BUILD_SHARED_LIBS)
    install(TARGETS xrNetServer LIBRARY
        DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    )
endif()
