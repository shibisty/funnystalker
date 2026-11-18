#pragma once
// net1376 (NG2b, doc/ng_plan.md §6c): GPU-проход назначения ламп кластерам (compute, Diligent), без Diligent в заголовке.
// Порт по Spartan Engine (MIT, Copyright (c) 2015-2026 Panos Karabelas), см. licenses/spartan-engine.txt.
// Вход - лампы УЖЕ в view-пространстве (ЦП переводит). Выход для сверки - число ламп в каждом кластере и счётчик переполнений,
// с задержкой в несколько кадров (кольцо staging-буферов); списки индексов остаются на GPU для прохода освещения (NG3).
#include <cstdint>
#include <vector>

namespace Diligent
{
struct ITexture;
}

namespace xray::render::dg
{
struct NgClusterLight
{
    float pos[3]; // view
    float range;
    float dir[3]; // view, единичный (spot)
    float cone_half; // рад; <0 - точечный
    float flags; // как NgLight::flags (битовые флаги, в float)
    float intensity;
    float invr2; // 1 / (0.95 range)^2 - как Ldynamic_pos.w у DG (NG3a)
    float spec; // L_spec = u_diffuse2s(цвет) - Ldynamic_color.w
    float color[4]; // rgb - Ldynamic_color (NG3a)
    // NG3a-4 (spot без тени): строки проекции текстуры конуса (m_lmap DG: view-пространство камеры -> uv), в порядке
    // (_11,_21,_31,_41), (_12,_22,_32,_42), (_14,_24,_34,_44): uv = (dot(P,r0), dot(P,r1)) / dot(P,r3)
    float lmap[12];
    float tex; // номер текстуры конуса в NgShadeInputs::lmap
    float pad[3];
};

struct NgClusterGrid
{
    float znear, zscale, zbias;
    float tan_x, tan_y;
    unsigned nx, ny, nz, max_lights;
};

struct NgClusterResult
{
    bool valid{}; // готов результат более раннего кадра
    unsigned tag{}; // метка кадра, для которого он посчитан
    unsigned overflow{}; // кластеров, где ламп больше max_lights
    std::vector<std::uint32_t> counts; // нижние 16 бит - число ламп (с учётом капа), по плоскому индексу
};

// Выполнить проход на GPU. tag != 0 - заодно поставить копию результата в очередь на чтение. false - GPU-путь недоступен
bool ng_cluster_assign(const NgClusterLight* lights, unsigned count, const NgClusterGrid& grid, unsigned tag, NgClusterResult& out);

// NG3a: освещение по спискам кластеров (compute, замена объёмов DG для допустимых ламп). Результат прибавляется к накопителю (UAV)
struct NgShadeInputs
{
    Diligent::ITexture* position{}; // rt_Position: z вида, R32F
    Diligent::ITexture* normal{}; // rt_Normal: RGBA16 UNORM
    Diligent::ITexture* color{}; // rt_Color: альбедо + блеск
    Diligent::ITexture* accum{}; // rt_Accumulator, RGBA16F с UAV
    Diligent::ITexture* material{}; // s_material: 3D RG8
    Diligent::ITexture* lmap[8]{}; // NG3a-4: проективные текстуры конусов spot (nullptr - слот не занят)
    float pos_decomp[4]{}; // pos_decompression_params
    float pbr[4]{}, pbr2[4]{}, wet[4]{}, foliage[4]{}, foliage2[4]{}, skin[4]{}, skin2[4]{};
};
bool ng_cluster_shade(const NgShadeInputs& in, const NgClusterGrid& grid, unsigned light_count);

void ng_cluster_release(); // до отпускания устройства (passes_release вызывает не нас - зовёт ClearEnv модуля NG)
} // namespace xray::render::dg
