#pragma once
// net378 (B3.1, doc/assets_plan.md): сборка level.b3 - прокси статики уровня, запись и чтение.
#include "B3Format.h"
#include "Proxy.h"

#include <map>

namespace xray::assets
{
struct LevelB3
{
    B3Header header{};
    std::vector<B3ProxyVisual> visuals; // по возрастанию visual
    std::vector<u16> indices;           // пул индексов прокси
};

struct BuildOptions
{
    ProxyOptions proxy;
    unsigned threads{}; // 0 - по числу ядер
};

struct BuildStats
{
    u32 visuals{};  // всего в уровне
    u32 proxied{};  // получили прокси
    u32 failed{};   // окно испорчено (индекс за пределами)
    u64 tris{};     // треугольников исходника у получивших прокси
    u64 proxy_tris{};
    float max_error{};
    struct Type
    {
        u32 visuals{};
        u64 tris{}, proxy_tris{};
    };
    std::map<u8, Type> by_type; // VisualType
    double seconds{};
};

// Прокси для статики уровня: normal и progressive (деревья - B3.3). fast - level.geomx или nullptr.
// sizes - размеры исходников (для заголовка).
LevelB3 build_level_b3(const Level& level, const Geometry& geom, const Geometry* fast, u64 size_level, u64 size_geom,
    u64 size_geomx, const BuildOptions& options, BuildStats& stats);

std::vector<u8> write_level_b3(const LevelB3& b3);
bool read_level_b3(Span file, LevelB3& out, std::string& error);

// Проверка собранного против исходника: окно каждой записи совпадает с видимым, индексы прокси - в
// пределах окна и только из вершин, на которые ссылается исходник. Пусто - всё верно.
std::string verify_level_b3(const LevelB3& b3, const Level& level, const Geometry& geom, const Geometry* fast);
} // namespace xray::assets
