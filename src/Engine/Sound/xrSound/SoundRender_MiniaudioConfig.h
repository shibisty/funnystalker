#pragma once
// net201: настройки сборки miniaudio - одни на все единицы, что включают
// miniaudio.h (реализация - SoundRender_Miniaudio.cpp, микшер -
// SoundRender_Mixer.cpp). Выключено то, что не нужно: движок, граф узлов,
// менеджер ресурсов, кодировщики, генераторы. Устройство (S4) - включено.
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_ENCODING
#define MA_NO_GENERATION

#if defined(_MSC_VER)
#   pragma warning(push, 0)
#elif defined(__clang__)
#   pragma clang diagnostic push
#   pragma clang diagnostic ignored "-Weverything"
#elif defined(__GNUC__)
#   pragma GCC diagnostic push
#   pragma GCC diagnostic ignored "-Wall"
#   pragma GCC diagnostic ignored "-Wextra"
#endif
#include "miniaudio/miniaudio.h"
#if defined(_MSC_VER)
#   pragma warning(pop)
#elif defined(__clang__)
#   pragma clang diagnostic pop
#elif defined(__GNUC__)
#   pragma GCC diagnostic pop
#endif
