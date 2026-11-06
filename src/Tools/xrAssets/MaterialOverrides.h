#pragma once
// net387 (B3.4.3, doc/assets_plan.md): правки материалов рендера человеком - gamedata/configs/b3_materials.ltx.
// Применяются к textures.b3 при сборке (xrAssetsBuild -textures), уровень берёт уже исправленные значения.
//
//   [metal]                 ; металлы: metalness = 1
//   mtl\mtl_barrel_*        ; имя или маска ('*' - любые символы, '?' - один)
//   [dielectric]            ; не металлы: metalness = 0 (снять ошибочную маску из [metal])
//   veh\veh_niva_glass
//   [material]              ; полная правка: albedo r g b (sRGB 0..1), roughness, metalness, opacity
//   veh\veh_niva_glass = roughness 0.1, albedo 0.05 0.05 0.05, opacity 0.2
//
// Порядок: [metal], затем [dielectric], затем [material]; внутри раздела - по порядку строк (поздняя главнее).
#include "TexturesB3.h"

#include <string>
#include <vector>

namespace xray::assets
{
struct MaterialRule
{
    std::string mask;       // нижний регистр, '\\'
    int line{};             // строка файла - для сообщений
    bool has_albedo{}, has_roughness{}, has_metalness{}, has_opacity{};
    float albedo[3]{};      // линейное (в файле - sRGB)
    float roughness{}, metalness{}, opacity{};
};

struct MaterialOverrides
{
    std::vector<MaterialRule> metal, dielectric, material;
    u32 hash{}; // FNV-1a байтов файла (0 - файла нет) - в B3TexturesHeader::overrides_hash
};

bool parse_material_overrides(Span ltx, MaterialOverrides& out, std::string& error);

// '*' - любая строка, '?' - один символ; сравнение без учёта регистра не нужно - всё уже в нижнем.
bool mask_match(const std::string& mask, const std::string& name);

struct OverrideStats
{
    u32 metal{}, dielectric{}, material{}; // затронуто записей
    std::vector<std::string> unused;       // "строка): маска" - правила, не совпавшие ни с одной текстурой
};

void apply_material_overrides(TexturesB3& b3, const MaterialOverrides& o, OverrideStats& stats);

// net388: заготовка b3_materials.ltx (UTF-8 с BOM, CRLF) - описание формата и пустые разделы, правил нет.
// xrAssetsBuild -textures пишет её, если файла нет.
std::string material_overrides_template();
} // namespace xray::assets
