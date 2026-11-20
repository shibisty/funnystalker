#pragma once
// net1435 (пакет 17): сетка кластеров света NG - геометрия без зависимостей от рендера.
// Вынесено из ng_lights.cpp (эталонная раскладка ламп по кластерам на ЦП), чтобы проверяться тестами
// (src/Tests/xrTests/test_render_ng.cpp); ng_lights.cpp зовёт эти функции. Тот же счёт повторён на HLSL в
// ng_cluster_gpu.cpp - при правке менять оба места.
// Алгоритм сетки - по Spartan Engine (MIT, Copyright (c) 2015-2026 Panos Karabelas), см. ng_lights.h.
// Зависит только от xrCore (Fvector, _min/_max); подключается после него.
#include <cmath>

namespace xray::render::ng_cluster
{
// Сетка в view-пространстве X-Ray (x вправо, y вверх, z вперёд): срезы по z - логарифмические.
struct Grid
{
    float znear, zscale, zbias, tan_x, tan_y;
};

// fov_y_deg - вертикальный угол обзора в градусах; aspect_h_over_w - высота / ширина (как fASPECT у движка).
inline Grid make_grid(float znear, float far_plane, float fov_y_deg, float aspect_h_over_w, u32 slices_z)
{
    Grid g;
    g.znear = znear;
    const float zfar = _max(far_plane, g.znear * 2.f);
    g.zscale = float(slices_z) / logf(zfar / g.znear);
    g.zbias = -logf(g.znear) * g.zscale;
    g.tan_y = tanf(deg2rad(fov_y_deg) * 0.5f);
    g.tan_x = g.tan_y / aspect_h_over_w;
    return g;
}

// AABB кластера (cx, cy, cz) сетки count_x на count_y - по Spartan cluster_view_space_aabb.
inline void cluster_aabb(const Grid& g, u32 count_x, u32 count_y, u32 cx, u32 cy, u32 cz, Fvector& mn, Fvector& mx)
{
    const float inv = 1.f / g.zscale;
    const float zn = _max(expf((float(cz) - g.zbias) * inv), g.znear);
    const float zf = expf((float(cz) + 1.f - g.zbias) * inv);
    const float x0 = (float(cx) / count_x * 2.f - 1.f) * g.tan_x, x1 = (float(cx + 1) / count_x * 2.f - 1.f) * g.tan_x;
    const float y0 = (1.f - float(cy + 1) / count_y * 2.f) * g.tan_y, y1 = (1.f - float(cy) / count_y * 2.f) * g.tan_y;
    mn.set(_min(_min(x0 * zn, x0 * zf), _min(x1 * zn, x1 * zf)), _min(_min(y0 * zn, y0 * zf), _min(y1 * zn, y1 * zf)), zn);
    mx.set(_max(_max(x0 * zn, x0 * zf), _max(x1 * zn, x1 * zf)), _max(_max(y0 * zn, y0 * zf), _max(y1 * zn, y1 * zf)), zf);
}

inline bool sphere_aabb(const Fvector& c, float r, const Fvector& mn, const Fvector& mx)
{
    const Fvector q = { _max(mn.x, _min(c.x, mx.x)), _max(mn.y, _min(c.y, mx.y)), _max(mn.z, _min(c.z, mx.z)) };
    const Fvector d = { c.x - q.x, c.y - q.y, c.z - q.z };
    return d.x * d.x + d.y * d.y + d.z * d.z <= r * r;
}

// Конус против сферы (Real-Time Rendering, 4-е изд., гл. 22) - по Spartan cone_intersects_sphere.
inline bool cone_sphere(const Fvector& apex, const Fvector& dir, float range, float cos_h, float sin_h, const Fvector& c, float r)
{
    const Fvector v = { c.x - apex.x, c.y - apex.y, c.z - apex.z };
    const float axial = v.x * dir.x + v.y * dir.y + v.z * dir.z;
    if (axial - r > range || axial + r < 0.f)
        return false;
    const float perp = sqrtf(_max(0.f, v.x * v.x + v.y * v.y + v.z * v.z - axial * axial));
    return cos_h * perp - sin_h * axial <= r;
}

// Задевает ли лампа кластер [mn, mx]. Точечная - сфера против AABB; прожектор - ещё и конус против сферы,
// описанной вокруг AABB. Проверка с запасом: лишний кластер допустим, пропущенный - дыра в свете.
inline bool light_hits(const Fvector& pos_v, const Fvector& dir_v, float range, bool spot, float cone_half, const Fvector& mn, const Fvector& mx)
{
    if (!sphere_aabb(pos_v, range, mn, mx))
        return false;
    if (!spot)
        return true;
    const Fvector c = { (mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f, (mn.z + mx.z) * 0.5f };
    const Fvector e = { mx.x - mn.x, mx.y - mn.y, mx.z - mn.z };
    const float rad = 0.5f * sqrtf(e.x * e.x + e.y * e.y + e.z * e.z);
    const float a = _max(cone_half, 1e-3f);
    return cone_sphere(pos_v, dir_v, range, cosf(a), sinf(a), c, rad);
}
} // namespace xray::render::ng_cluster
