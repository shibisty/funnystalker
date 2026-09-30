#pragma once
// net378 (B3.1, doc/assets_plan.md): формат level.b3 - данные конвейера ресурсов рядом с уровнем.
//
// Только стандартная библиотека: заголовок читают и инструмент (xrAssetsBuild), и движок.
// Файл - чанки X-Ray (u32 id, u32 размер, тело), как level и level.geom.
//
// Прокси видимого - свой список индексов поверх вершин ТОГО ЖЕ окна исходника (level.geomx для
// видимых с быстрым путём, иначе level.geom): индексы - относительно vbase, как у исходных,
// новых вершин нет. Окно исходника записано целиком: движок сверяет его со своим видимым и,
// если не совпало (уровень пересобран, правка в игре), просто не берёт прокси этого видимого.
#include <cstdint>

namespace xray::assets
{
constexpr std::uint32_t b3_version = 1;

enum B3Chunk : std::uint32_t
{
    B3_HEADER = 1,         // B3Header
    B3_PROXY_VISUALS = 2,  // u32 count + B3ProxyVisual[count]
    B3_PROXY_INDICES = 3,  // u32 count + u16[count] - общий пул индексов прокси
    // зарезервировано: 4 - прокси деревьев (B3.3), 5 - материалы шейдеров (B3.4), 6 - кластеры (B9)
};

enum B3Source : std::uint8_t
{
    B3_SOURCE_GEOM = 0,  // level.geom
    B3_SOURCE_GEOMX = 1, // level.geomx (быстрый путь: только позиции)
};

enum B3Flags : std::uint32_t
{
    B3_FLAG_LOCK_BORDER = 1u << 0, // края видимых не двигались (без щелей между соседями)
};

#pragma pack(push, 4)
struct B3Header
{
    std::uint32_t version;
    std::uint32_t flags;      // B3Flags
    float error;              // заданная ошибка прокси, м
    std::uint32_t visuals;    // видимых в level (fsL_VISUALS) при сборке
    std::uint64_t size_level; // размеры исходников при сборке - для сообщения «устарел»
    std::uint64_t size_geom;
    std::uint64_t size_geomx;
};
static_assert(sizeof(B3Header) == 40);

struct B3ProxyVisual
{
    std::uint32_t visual;     // индекс видимого в fsL_VISUALS
    std::uint8_t source;      // B3Source
    std::uint8_t flags;       // B3Flags (младшие биты)
    std::uint16_t reserved;
    std::uint32_t vb, vbase, vcount; // окно исходника: буфер вершин, начало, число
    std::uint32_t ib, ibase, icount; // буфер индексов, начало, число (полное окно SWI у progressive)
    std::uint32_t hash;       // FNV-1a индексов окна и позиций их вершин - для пересборки по частям
    std::uint32_t proxy_offset; // в пуле B3_PROXY_INDICES
    std::uint32_t proxy_count;  // индексов (кратно 3)
    float error;              // достигнутая ошибка, м
};
static_assert(sizeof(B3ProxyVisual) == 48);
#pragma pack(pop)
} // namespace xray::assets
