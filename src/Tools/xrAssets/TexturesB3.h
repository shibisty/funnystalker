#pragma once
// net385 (B3.4.1, doc/assets_plan.md): textures.b3 - материал рендера на диффузную текстуру: среднее
// альбедо, альфа, глянец из _bump, шероховатость (временно из глянца), кандидаты в металлы.
// Библиотека считает по байтам; какие файлы и откуда - решает вызывающий (инструмент, позже движок).
#include "Core/xrCore/common/B3Format.hpp"
#include "TextureSource.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace xray::assets
{
struct TexturesB3
{
    B3TexturesHeader header{};
    std::vector<B3Texture> records; // по возрастанию имени
    std::string names;              // пул B3T_NAMES
};

// Имя текстуры в пуле.
const char* texture_name(const TexturesB3& b3, const B3Texture& t);
// Поиск по имени (нижний регистр, '\\'); nullptr - нет.
const B3Texture* find_texture(const TexturesB3& b3, const std::string& name);

// Имя, как в движке: нижний регистр, разделитель '\\', без расширения.
std::string normalize_texture_name(std::string name);

// Диффузная ли это текстура (а не bump, normal map, куб): по имени и .thm (может быть nullptr).
bool is_diffuse_texture(const std::string& name, const ThmInfo* thm);

// Кандидат в металлы: модель освещения .thm со стороной Metal или папка mtl\.
bool is_metal_candidate(const std::string& name, const ThmInfo* thm);

// Шероховатость из глянца по b3_roughness_mapping.
float roughness_from_gloss(float gloss);

// Одна текстура. thm_bytes / bump_dds могут быть пустыми (data == nullptr); bump_missing - в .thm
// указан bump, но файла нет. max_side - большая сторона мипа, по которому считаем.
bool compute_texture(const std::string& name, Span dds, Span thm_bytes, Span bump_dds, bool bump_missing,
    unsigned max_side, B3Texture& out, std::string& error);

// Чтение файла по пути относительно корня текстур ("wall\\wall_01.dds"); false - нет файла.
using ReadFile = std::function<bool(const std::string& relative_path, std::vector<u8>& bytes)>;

struct TexturesOptions
{
    unsigned max_side{ 64 };
    unsigned threads{}; // 0 - по числу ядер
};

struct TexturesStats
{
    u32 files{};         // .dds на входе
    u32 records{};
    u32 skipped_bump{};  // bump / normal map (по имени, типу .thm или как чей-то bump_name)
    u32 skipped_cube{};
    u32 failed{};
    u32 with_alpha{}, with_bump{}, bump_missing{}, no_thm{}, metal_candidates{}, with_detail{};
    std::map<u8, u32> by_format; // B3TexFormat
    std::vector<std::string> errors; // "имя: причина", первые 32
    double seconds{};
};

// names - имена .dds без расширения (как в normalize_texture_name). .thm и bump читаются через read.
TexturesB3 build_textures_b3(const std::vector<std::string>& names, const ReadFile& read,
    const TexturesOptions& options, TexturesStats& stats);

std::vector<u8> write_textures_b3(const TexturesB3& b3);
bool read_textures_b3(Span file, TexturesB3& out, std::string& error);
} // namespace xray::assets
