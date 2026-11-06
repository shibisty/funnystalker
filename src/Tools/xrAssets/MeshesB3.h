#pragma once
// net392 (B3.5.1, doc/assets_plan.md): meshes.b3 - прокси частей моделей (формат - Common/B3Format.hpp).
// Прокси - подмножество вершин части, ошибка подобрана по маске тени (fit_proxy_by_shadow): 5, 2, 1, 0.5,
// 0.25 см, первая с мягким расхождением <= допуска; у шейдеров *aref* маска - с альфа-тестом текстуры.
#include "Core/xrCore/common/B3Format.hpp"
#include "OgfSource.h"
#include "TexturesB3.h" // ReadFile

#include <string>
#include <vector>

namespace xray::assets
{
struct MeshesB3
{
    B3MeshesHeader header{};
    std::vector<B3MeshPart> parts;
    std::vector<u16> indices;
    std::string names; // пул строк B3MS_NAMES
};

struct MeshesOptions
{
    float errors[5]{ 0.05f, 0.02f, 0.01f, 0.005f, 0.0025f }; // м, по убыванию
    float shadow_tolerance{ 0.05f };
    u32 mask_resolution{ 128 };
    unsigned threads{}; // 0 - по числу ядер
};

struct MeshesStats
{
    u32 models{}, parts{};
    u32 skipped{};  // части с неизвестным форматом вершин
    u32 failed{};   // модели, которые не читаются (ошибки - в errors)
    u32 proxied{}, refined{}, rejected{};
    u64 tris{}, proxy_tris{}, lowest_tris{}; // треугольники окон; у частей без прокси proxy = исходник
    std::vector<std::string> errors; // "модель: причина", первые 32
    double seconds{};
};

// models - пути моделей (normalize_model_name), по ним read_meshes читает "<путь>.ogf" (разделитель '\\');
// read_textures - текстуры для альфа-теста ("<имя>.dds"). Файл одинаков при любом числе потоков.
MeshesB3 build_meshes_b3(const std::vector<std::string>& models, const ReadFile& read_meshes,
    const ReadFile& read_textures, const MeshesOptions& options, MeshesStats& stats);

std::vector<u8> write_meshes_b3(const MeshesB3& b3);
bool read_meshes_b3(Span file, MeshesB3& out, std::string& error);

const char* mesh_name(const MeshesB3& b3, u32 offset);
// Запись части модели (путь - как в normalize_model_name); nullptr - нет.
const B3MeshPart* find_mesh_part(const MeshesB3& b3, const std::string& model, u32 part);

// Проверка против OGF: части на месте, окно и хеш совпадают, индексы прокси - в вершинах окна. Пусто - всё верно.
std::string verify_meshes_b3(const MeshesB3& b3, const ReadFile& read_meshes);
} // namespace xray::assets
