#pragma once
// net932 (RS4.0): разбор времени загрузки модели (CModelPool::Instance_Load) - на что уходят миллисекунды:
// буферы GPU (VB/IB), шейдеры/текстуры (shader.create), движения (LoadMotions), остальное (разбор ogf, кости).
#include <chrono>

namespace xray::render::model_stats
{
struct Acc
{
    unsigned long long buffers_ns = 0, shaders_ns = 0, motions_ns = 0;
    // net933: скелет - дети (разбор вершин, в т.ч. буферы и шейдеры), кости/IK (LoadSkeleton), AfterLoad, грани костей
    unsigned long long children_ns = 0, skeleton_ns = 0, afterload_ns = 0, faces_ns = 0;
    unsigned buffers = 0, shaders = 0;
};
inline Acc& acc()
{
    thread_local Acc a;
    return a;
}
inline unsigned long long now_ns()
{
    return (unsigned long long)std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
struct Scope
{
    unsigned long long& slot;
    unsigned long long t0;
    explicit Scope(unsigned long long& s) : slot(s), t0(now_ns()) {}
    ~Scope() { slot += now_ns() - t0; }
};
} // namespace xray::render::model_stats

// net934 (RS4.1): сборка базовой модели на фоновом потоке. Пока ctx() не пуст (поток сборки), всё, что трогает
// GPU и общие карты (буферы, SGeometry, shader.create, LOD по имени, движения - motions_container без замка),
// не выполняется, а откладывается в списки; CModelPool::AsyncPoll на главном потоке выполняет их по порядку:
// gpu (буферы) -> later (геометрия, шейдеры, LOD) -> motions.
#include <functional>
#include <vector>
namespace xray::render::model_async
{
struct Deferred
{
    std::vector<std::function<void()>> gpu, later, motions;
};
inline Deferred*& ctx()
{
    thread_local Deferred* d = nullptr;
    return d;
}
} // namespace xray::render::model_async
