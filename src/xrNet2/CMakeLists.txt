# Стенд шага 7 собирается отдельно от движка: он проверяет транспорт, а не игру,
# и тащить ради него engine.sln значило бы связать проверку с тем, что она не
# проверяет. Внутрь движка xrNet2 приедет отдельным проектом, когда появится
# первый потребитель - кодек шага 8.
cmake_minimum_required(VERSION 3.15)
project(xrNet2Probe CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(XRAY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(STAGE "${XRAY_ROOT}/build/deps/stage" CACHE PATH "куда build_net2.cmd положил зависимости")

if(NOT EXISTS "${STAGE}/lib/cmake/GameNetworkingSockets")
    message(FATAL_ERROR "Зависимости не собраны. Сначала: tools\\deps\\build_net2.cmd")
endif()

# Конфиг GNS изнутри делает find_dependency(Protobuf) и find_dependency(OpenSSL),
# и обе надо подготовить здесь - вложенные find_dependency ищут по общим путям, а
# не по тем, что переданы в find_package снаружи.
list(APPEND CMAKE_PREFIX_PATH "${STAGE}")

# То же место, где спотыкался build_net2.cmd: на MSVC FindOpenSSL вычисляет
# OPENSSL_CRYPTO_LIBRARY из LIB_EAY_* и затирает всё, что передали снаружи.
# find_library пропускает поиск, если переменная уже в кэше.
set(OPENSSL_INCLUDE_DIR "${XRAY_ROOT}/sdk/include" CACHE PATH "")
set(LIB_EAY_RELEASE "${XRAY_ROOT}/sdk/libraries/x64/libcrypto.lib" CACHE FILEPATH "")
set(LIB_EAY_DEBUG "${XRAY_ROOT}/sdk/libraries/x64/libcrypto.lib" CACHE FILEPATH "")
set(OPENSSL_USE_STATIC_LIBS OFF CACHE BOOL "")

find_package(GameNetworkingSockets REQUIRED)

add_executable(net2_probe
    xrNet2.h
    xrNet2_gns.cpp
    probe/net2_probe.cpp
)

target_link_libraries(net2_probe PRIVATE GameNetworkingSockets::static)

# libcrypto подключён как import lib, значит рядом с exe нужна его DLL - та же,
# что уже лежит у движка.
add_custom_command(TARGET net2_probe POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${XRAY_ROOT}/bin/x64/Release/libcrypto-3-x64.dll" "$<TARGET_FILE_DIR:net2_probe>"
)
