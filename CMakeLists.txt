cmake_minimum_required(VERSION 3.23)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(PreProjectInit)

calculate_xray_build_id(XRAY_BUILD_ID)
project(OpenXRay
    DESCRIPTION "OpenXRay is an improved version of the X-Ray Engine, \
                the game engine used in the world-famous S.T.A.L.K.E.R. game series by GSC Game World."
    VERSION 1.6.02.${XRAY_BUILD_ID}
    HOMEPAGE_URL "https://github.com/OpenXRay/xray-16"
    LANGUAGES CXX C
)

# net177: целевые платформы форка - Windows и Linux на x86_64 и ARM64;
# macOS и Android - в планах (их ветки в коде не удаляются). BSD, Haiku,
# 32-bit x86/ARM, RISC-V, PowerPC, E2K убраны.
if (NOT CMAKE_SYSTEM_NAME MATCHES "^(Windows|Linux|Darwin|Android)$")
    message(FATAL_ERROR "Unsupported system '${CMAKE_SYSTEM_NAME}': supported are Windows and Linux (macOS, Android planned)")
endif()
if (NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|aarch64|arm64|ARM64)$")
    message(FATAL_ERROR "Unsupported architecture '${CMAKE_SYSTEM_PROCESSOR}': supported are x86_64 and ARM64")
endif()

option(BUILD_SHARED_LIBS "Build shared libraries"     ${BUILD_SHARED_LIBS_DEFAULT_VALUE})

option(XRAY_USE_LUAJIT   "Use LuaJIT"                 ON)
option(XRAY_USE_ASAN     "Use AddressSanitizer"       OFF)
option(XRAY_USE_TSAN     "Use ThreadSanitizer (net771, E6)" OFF)
option(XRAY_ENABLE_TRACY "Enable tracy profiler"      OFF)

include(XRay.Build)
# net178: упаковка под дистрибутивы (cpack, ArchLinux, debian, flatpak)
# убрана вместе с XRay.Packaging.cmake; установка (install) осталась.

enable_testing() # net185: ctest запускает src/xrTests

add_subdirectory(Externals)
add_subdirectory(src)
add_subdirectory(res)
add_subdirectory(misc)
