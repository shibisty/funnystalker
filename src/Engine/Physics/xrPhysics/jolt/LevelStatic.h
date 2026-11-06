#pragma once
// net243 (P2.2, doc/physics_plan.md §2.6): статика уровня в мире Jolt - из модели CDB
// (ObjectSpace.Static, материалы уже индексы GMLib), с кэшем на диске.
//
// Кэш - рядом с кэшем CDB (cdb_cache/<уровень>/jolt_static.bin). Ключ - crc32 вершин и
// треугольников модели и их число; внутри - форма Jolt со своей проверкой версии Jolt и
// crc32 содержимого. Не совпало, испорчено - строим заново и перезаписываем.
// Номер треугольника CDB - данные треугольника Jolt (RayHit::triangle): по нему флаги
// X-Ray (suppress_wm и т. п.) берутся из того же CDB::TRI.
#include "JoltWorld.h"

namespace CDB
{
class TRI;
}

namespace ph
{
struct LevelStaticInfo
{
    BodyId body; // недействительный - статику построить не удалось
    bool from_cache{};
    bool cache_written{};
    u32 materials{}; // разных материалов (лимит Jolt на сетку - 32)
    u32 two_sided{}; // net314: треугольников с обратной копией
    float key_ms{}; // crc32 модели
    float build_ms{}; // сборка сетки или загрузка кэша
    u64 cache_bytes{};
    u64 shape_bytes{};
};

// Всё целиком: ключ, кэш (cache_file - полный путь после FS.update_path; nullptr - без
// кэша), сборка при промахе и запись кэша.
LevelStaticInfo add_level_static(IWorld& world, const Fvector* verts, u32 vert_count, const CDB::TRI* tris,
    u32 tri_count, pcstr cache_file);

// Части - для тестов (без FS) и замеров.
struct LevelStaticKey
{
    u32 model_crc{}; // crc32 вершин и треугольников
    u32 vert_count{};
    u32 tri_count{};
};
XRPHYSICS_API LevelStaticKey level_static_key(const Fvector* verts, u32 vert_count, const CDB::TRI* tris, u32 tri_count);
// net314: треугольники Jolt в симуляции односторонние, у ODE (tri-collider X-Ray) - двусторонние:
// решётка пола, сделанная одной плоскостью лицом вниз, для ODE - пол, для Jolt - ничто (ящик
// проваливался под решётку; капсула актёра стояла - CharacterVirtual видит обратные стороны).
// Треугольник, смотрящий вниз круче two_sided_normal_y (нормаль по mknormal X-Ray), идёт в сетку
// ещё и обратной копией (с тем же номером TRI). Стены и полы - как были
constexpr float two_sided_normal_y = -0.3f;
XRPHYSICS_API bool level_static_two_sided(const Fvector* verts, const CDB::TRI& tri);
// Сетка из CDB: материал - TRI::material, данные треугольника - номер TRI
XRPHYSICS_API BodyId add_level_static_mesh(IWorld& world, const Fvector* verts, u32 vert_count, const CDB::TRI* tris, u32 tri_count);
// Содержимое файла кэша и обратно; unpack проверяет ключ, версии и crc32 содержимого
XRPHYSICS_API bool pack_level_static(const IWorld& world, BodyId body, const LevelStaticKey& key, std::vector<u8>& file);
XRPHYSICS_API BodyId unpack_level_static(IWorld& world, const void* file, size_t size, const LevelStaticKey& key);
} // namespace ph
