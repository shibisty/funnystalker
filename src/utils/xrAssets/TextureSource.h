#pragma once
// net385 (B3.4.1, doc/assets_plan.md): чтение текстур без движка - DDS (заголовок, выбор малого мипа,
// распаковка BC1-BC5 и несжатых форматов в RGBA8) и .thm (параметры текстуры из SDK).
// Только стандартная библиотека; байты приходят снаружи, как в LevelSource.
// Форматы - как у движка: Layers/xrRender/ETextureParams.cpp (.thm), DDS - по спецификации D3D.
#include "LevelSource.h"

#include <string>
#include <vector>

namespace xray::assets
{
struct DdsInfo
{
    u32 width{}, height{}; // основной мип
    u32 mips{};            // в цепочке (>= 1)
    u8 format{};           // B3TexFormat
    bool cube{};
    bool has_alpha{};      // формат несёт альфу (BC2/BC3, RGBA с маской, A8, L8A8; BC1 - нет, см. ниже)
    size_t data_offset{};  // начало данных основного мипа
    // несжатые: маски каналов и байт на тексель
    u32 bpp_bytes{};
    u32 mask_r{}, mask_g{}, mask_b{}, mask_a{};
};

bool parse_dds(Span file, DdsInfo& out, std::string& error);

// Мип level: размер и байты внутри файла (грань +X для кубов).
struct DdsMip
{
    u32 width{}, height{};
    Span bytes;
};
bool dds_mip(Span file, const DdsInfo& info, u32 level, DdsMip& out);

// Первый мип, у которого большая сторона <= max_side (или последний в цепочке).
u32 dds_pick_mip(const DdsInfo& info, u32 max_side);

// Распаковка мипа в RGBA8 (width*height*4). BC1 без альфа-режима даёт альфу 255; в режиме 3 цветов -
// прозрачный чёрный (альфа 0), как у железа. BC4 - в R=G=B, BC5 - R, G, B = 0.
bool decode_mip(const DdsInfo& info, const DdsMip& mip, std::vector<u8>& rgba, std::string& error);

// .thm (ETextureParams): то, что нужно конвейеру.
struct ThmInfo
{
    u32 format{};
    u32 flags{};
    u32 type{};            // 0 картинка, 1 куб, 2 bump, 3 normal map, 4 terrain
    std::string detail_name;
    float detail_scale{};
    u32 material{};        // 0 OrenNayar-Blin, 1 Blin-Phong, 2 Phong-Metal, 3 Metal-OrenNayar
    float material_weight{};
    u32 bump_mode{};
    float bump_height{};
    std::string bump_name;
    std::string ext_normal_map;

    static constexpr u32 flag_has_alpha = 1u << 25; // STextureParams::flHasAlpha
    bool has_alpha() const { return (flags & flag_has_alpha) != 0; }
};

bool parse_thm(Span file, ThmInfo& out, std::string& error);

// sRGB (0..255) -> линейное (0..1).
float srgb_to_linear(u8 v);
} // namespace xray::assets
