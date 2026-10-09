#pragma once

namespace xray::render::RENDER_NAMESPACE
{
namespace sun
{
struct ray
{
    ray() {}
    ray(Fvector3 const& pos, Fvector3 const& dir) : D(dir), P(pos) {}
    Fvector3 D;
    Fvector3 P;
};

struct cascade
{
    cascade() : reset_chain(false) {}
    Fmatrix xform;
    xr_vector<ray> rays;
    float size;
    float bias;
    bool reset_chain;
    // net453: кэш каскада (render_phase_sun.cpp) - когда и откуда рисован последний раз
    u32 cache_frame{ u32(-1) };
    Fvector cache_pos{};
    Fvector cache_dir{};
    Fvector cache_sun{};
    bool skip{}; // в этом кадре не рисуется - карта и xform прошлые
};

} // namespace sun
} // namespace xray::render::RENDER_NAMESPACE
