#pragma once

#if defined(_WIN32)
#   define XR_PLATFORM_WINDOWS
#   define _XRAY_PLATFORM_MARKER "Windows"
#elif defined(__linux__)
#   define XR_PLATFORM_LINUX
#   define XR_PLATFORM_POSIX
#   define _XRAY_PLATFORM_MARKER "Linux"
#elif defined(__APPLE__)
#   define XR_PLATFORM_APPLE
#   define XR_PLATFORM_POSIX
#   define _XRAY_PLATFORM_MARKER "Apple"
#else
// net177: платформы форка - Windows и Linux (Android - ветка __linux__),
// macOS - в планах. BSD и Haiku убраны; оставшиеся в коде ветки
// XR_PLATFORM_BSD/XR_PLATFORM_HAIKU мертвы и вычищаются по мере правок.
#   error Unsupported platform
#endif

#if defined(_M_X64) || defined(__amd64__) || defined(__x86_64__)
#   define XR_ARCHITECTURE_X64
#   define _XRAY_ARCHITECTURE_MARKER "64-bit"
#elif defined (_M_ARM64) || defined(__aarch64__)
#   define XR_ARCHITECTURE_ARM64
#   define _XRAY_ARCHITECTURE_MARKER "ARM 64-bit"
#else
// net177: архитектуры - только x86_64 и ARM64. 32-bit x86/ARM, RISC-V,
// PowerPC, E2K убраны; их ветки в коде мертвы и вычищаются по мере правок.
#   error Unsupported architecture
#endif

#if defined(_MSC_VER)
#define XR_COMPILER_MSVC _MSC_VER
#elif defined(__GNUC__)
#define XR_COMPILER_GCC __GNUC__
#else
#error Unsupported compiler
#endif
#include "Core/xrCore/common/Compiler.inl"

#if defined(XR_PLATFORM_WINDOWS)
#include "Core/xrCore/common/PlatformWindows.inl"
#elif defined(XR_PLATFORM_LINUX)
#include "Core/xrCore/common/PlatformLinux.inl"
#elif defined(XR_PLATFORM_APPLE)
#include "Core/xrCore/common/PlatformApple.inl"
#else
#error Provide Platform.inl file for your platform
#endif

#ifdef XRAY_STATIC_BUILD
#   define _XRAY_STATIC_BUILD_MARKER "static"
#else
#   define _XRAY_STATIC_BUILD_MARKER "shared"
#endif

#ifdef MASTER_GOLD
#   define _XRAY_MASTER_GOLD_MARKER " Master Gold"
#else
#   define _XRAY_MASTER_GOLD_MARKER
#endif

#if defined(NDEBUG)
#   define _XRAY_CONFIGURATION_MARKER "Release"
#elif defined(MIXED)
#   define _XRAY_CONFIGURATION_MARKER "Mixed"
#elif defined(DEBUG)
#   define _XRAY_CONFIGURATION_MARKER "Debug"
#else
#   error Unknown configuration
#endif

#define XRAY_BUILD_CONFIGURATION _XRAY_CONFIGURATION_MARKER _XRAY_MASTER_GOLD_MARKER
#define XRAY_BUILD_CONFIGURATION2 _XRAY_PLATFORM_MARKER " " _XRAY_ARCHITECTURE_MARKER ", " _XRAY_STATIC_BUILD_MARKER
