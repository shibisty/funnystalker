// net243 (P2.2): замер статики уровня на Jolt. См. PHJoltProbe.h.
#include "StdAfx.h"
#include "PHJoltProbe.h"
#include "PhysicsCommon.h" // fixed_step
#include "jolt/LevelStatic.h"

#include "Engine/xrEngine/xr_area.h"
#include "Engine/xrEngine/materials/GameMtlLib.h"

#include <chrono>
#include <random>

namespace
{
using clock_type = std::chrono::steady_clock;

float us_since(clock_type::time_point t0)
{
    return std::chrono::duration<float, std::micro>(clock_type::now() - t0).count();
}

pcstr material_name(u16 idx)
{
    const SGameMtl* m = idx < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(idx) : nullptr;
    return m ? m->m_Name.c_str() : "?";
}

struct RayStats
{
    // near/far - макросы windows.h (пустые), поэтому close_hits/far_hits
    u32 rays{}, both_miss{}, both_hit{}, same_tri{}, close_hits{}, far_hits{}, only_cdb{}, only_jolt{}, front{};
    float cdb_us{}, jolt_us{};
    u32 examples{};
};

void compare_ray(ph::IWorld& world, CDB::COLLIDER& collider, const CDB::MODEL& model, const Fvector& from,
    const Fvector& dir, float range, RayStats& s)
{
    ++s.rays;
    auto t0 = clock_type::now();
    collider.ray_query(CDB::OPT_ONLYNEAREST, &model, from, dir, range);
    s.cdb_us += us_since(t0);
    const bool cdb_hit = collider.r_count() > 0;
    const CDB::RESULT* r = cdb_hit ? collider.r_begin() : nullptr;

    ph::RayHit hit;
    t0 = clock_type::now();
    const bool jolt_hit = world.ray(from, dir, range, hit);
    s.jolt_us += us_since(t0);

    if (!cdb_hit && !jolt_hit)
    {
        ++s.both_miss;
        return;
    }
    if (cdb_hit != jolt_hit)
    {
        ++(cdb_hit ? s.only_cdb : s.only_jolt);
        if (s.examples++ < 8)
        {
            const float d = cdb_hit ? r->range : hit.distance;
            const u32 tri = cdb_hit ? u32(r->id) : hit.triangle;
            DiagMsg("~ [ph] jolt ray: only %s, tri %u (%s) at %.2f m, from [%.1f,%.1f,%.1f] dir [%.2f,%.2f,%.2f]",
                cdb_hit ? "cdb" : "jolt", tri, material_name(u16(model.get_tris()[tri].material)), d, VPUSH(from),
                VPUSH(dir));
        }
        return;
    }
    ++s.both_hit;
    s.same_tri += u32(r->id) == hit.triangle;
    const float diff = _abs(r->range - hit.distance);
    if (diff < 0.01f)
        ++s.close_hits;
    else
    {
        ++s.far_hits;
        if (s.examples++ < 8)
            DiagMsg("~ [ph] jolt ray: cdb tri %d (%s) at %.3f m, jolt tri %u (%s) at %.3f m", r->id,
                material_name(u16(model.get_tris()[r->id].material)), r->range, hit.triangle,
                material_name(hit.material), hit.distance);
    }
    s.front += dir.dotproduct(hit.normal) < 0.f; // лицом к лучу
}
} // namespace

void ph_jolt_static_probe(CObjectSpace& object_space)
{
    if (!XR_DIAG || !strstr(Core.Params, "-ph_jolt_static")) // net750: только Debug/Mixed
        return;
    ZoneScoped;

    const CDB::MODEL& model = *object_space.GetStaticModel();
    const bool use_cache = !strstr(Core.Params, "-no_cdb_cache");
    string_path cache;
    strconcat(cache, "cdb_cache" DELIMITER, FS.get_path("$level$")->m_Add, "jolt_static.bin");
    FS.update_path(cache, "$app_data_root$", cache);

    const auto world = ph::create_jolt_world({});
    const ph::LevelStaticInfo info = ph::add_level_static(*world, model.get_verts(), u32(model.get_verts_count()),
        model.get_tris(), u32(model.get_tris_count()), use_cache ? cache : nullptr);
    if (!info.body.valid())
    {
        Msg("! [ph] jolt static: build failed (%zu tris, %u materials)", size_t(model.get_tris_count()), info.materials);
        return;
    }
    Msg("* [ph] jolt static: %zu tris, %u materials, %s %.0f ms (key %.0f ms), shape %llu KB, cache %llu KB%s",
        size_t(model.get_tris_count()), info.materials, info.from_cache ? "cache" : "build", info.build_ms, info.key_ms,
        (unsigned long long)(info.shape_bytes / 1024), (unsigned long long)(info.cache_bytes / 1024),
        info.from_cache ? "" : (info.cache_written ? ", cache written" : ", cache not written"));
    world->step(fixed_step); // дерево широкой фазы

    // Лучи: сверху вниз по всему уровню и в случайных направлениях изнутри его объёма
    const Fbox& box = object_space.GetBoundingVolume();
    std::mt19937 rng(243);
    std::uniform_real_distribution<float> X(box.vMin.x, box.vMax.x), Y(box.vMin.y, box.vMax.y),
        Z(box.vMin.z, box.vMax.z), U(-1.f, 1.f);
    CDB::COLLIDER collider;
    RayStats down, any;
    const float height = box.vMax.y - box.vMin.y + 20.f;
    for (int i = 0; i < 4096; ++i)
        compare_ray(*world, collider, model, {X(rng), box.vMax.y + 10.f, Z(rng)}, {0.f, -1.f, 0.f}, height, down);
    for (int i = 0; i < 4096; ++i)
    {
        Fvector dir{U(rng), U(rng), U(rng)};
        if (dir.square_magnitude() < 0.01f)
            dir.set(0.f, -1.f, 0.f);
        dir.normalize();
        compare_ray(*world, collider, model, {X(rng), Y(rng), Z(rng)}, dir, 200.f, any);
    }
    for (const auto& [name, s] : {std::pair<pcstr, const RayStats&>{"down", down}, {"any", any}})
    {
        Msg("* [ph] jolt rays %s: %u, miss %u, hit %u (same tri %u, <1 cm %u, farther %u, front %u), only cdb %u, "
            "only jolt %u; ray cdb %.2f us, jolt %.2f us",
            name, s.rays, s.both_miss, s.both_hit, s.same_tri, s.close_hits, s.far_hits, s.front, s.only_cdb, s.only_jolt,
            s.cdb_us / s.rays, s.jolt_us / s.rays);
    }
}
