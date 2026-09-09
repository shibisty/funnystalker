#pragma once

#include "light.h"
#include "Light_Package.h"

namespace xray::render::RENDER_NAMESPACE
{
class CLight_DB
{
private:
    xr_vector<ref_light> v_static;
    xr_vector<ref_light> v_hemi;

public:
    ref_light sun;
    light_Package package;

public:
    void add_light(light* L);

    void Load(IReader* fs);
#if RENDER != R_R1
    void LoadHemi();
#endif
    void Unload();

    light* Create();
    void Update();

    CLight_DB();
    ~CLight_DB();

    // Для описи загрузки уровня: сколько источников реально доехало.
    // Полусферические лежат в build.lights - отдельном файле, который читает
    // LoadHemi(), и его отсутствие ничем себя не выдаёт: сцена просто теряет
    // общий свет при живых солнце и тенях.
    size_t static_count() const { return v_static.size(); }
    size_t hemi_count() const { return v_hemi.size(); }
};
} // namespace xray::render::RENDER_NAMESPACE
