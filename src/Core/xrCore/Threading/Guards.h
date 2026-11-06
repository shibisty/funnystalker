#pragma once
// net770 (E5, doc/architecture_plan.md): проверки владения и фаз.
//
// Владение - ExclusiveGuard: участок, где объект меняется, может быть только у одного потока за раз (тот же поток -
// повторно, вложенно). Второй поток в этот момент - не мусор через 200 мс, а FATAL сразу, с обоими потоками из
// реестра (роль, имя, стадия): XR_EXCLUSIVE(m_guard, "render graph"). Только проверить, что сейчас участок не у
// другого потока (запись в мир физики при шаге) - XR_ASSERT_FREE(m_guard, "jolt set_transform").
//
// Фазы - чего нельзя делать в какой стадии кадра. Пока одно правило: пока идёт рендер (стадия render - рендер и его
// задачи читают мир), мир не пишут: XR_ASSERT_NOT_DURING_RENDER("spatial_move"). Нарушение фазы - мягкое: один раз
// на место в коде - в лог со стеком и в самописец; -strict_phase - FATAL.
//
// XR_ASSERT_MAIN("what") - только главный поток (xrJobs::AssertMainThreadStage).
//
// Всё это - только Debug и Mixed (XR_DIAG); в Release макросы пустые, поля-стражи остаются (12 байт).
#include <atomic>

#include "Core/xrCore/xr_diag.h"

namespace xrJobs
{
XRCORE_API void AssertMainThreadStage(const char* what); // Jobs.hpp
}

namespace Threading
{
class XRCORE_API ExclusiveGuard
{
    std::atomic<unsigned long long> m_owner{ 0 }; // id потока ОС, 0 - свободен
    unsigned m_depth{ 0 };                        // меняет только владелец

public:
    void enter(const char* what) noexcept;
    void leave() noexcept;
    // свободен или у этого же потока; иначе FATAL
    void assert_free(const char* what) const noexcept;
};

class ExclusiveScope
{
    ExclusiveGuard& m_guard;

public:
    ExclusiveScope(ExclusiveGuard& guard, const char* what) noexcept : m_guard(guard) { m_guard.enter(what); }
    ~ExclusiveScope() { m_guard.leave(); }
    ExclusiveScope(const ExclusiveScope&) = delete;
    ExclusiveScope& operator=(const ExclusiveScope&) = delete;
};

// Фаза рендера: ставит CRenderDevice::StageRender (счётчик - вложенность)
XRCORE_API void SetRenderActive(bool active) noexcept;
[[nodiscard]] XRCORE_API bool RenderActive() noexcept;

class RenderPhaseScope
{
public:
    RenderPhaseScope() noexcept { SetRenderActive(true); }
    ~RenderPhaseScope() { SetRenderActive(false); }
    RenderPhaseScope(const RenderPhaseScope&) = delete;
    RenderPhaseScope& operator=(const RenderPhaseScope&) = delete;
};

// Мягкое нарушение фазы: один раз на (file, line) - в лог со стеком и в самописец; -strict_phase - FATAL
XRCORE_API void PhaseViolation(const char* what, const char* rule, const char* file, int line) noexcept;
} // namespace Threading

#define XR_GUARD_CONCAT2(a, b) a##b
#define XR_GUARD_CONCAT(a, b) XR_GUARD_CONCAT2(a, b)

#if XR_DIAG
#   define XR_EXCLUSIVE(guard, what) ::Threading::ExclusiveScope XR_GUARD_CONCAT(xr_exclusive_, __LINE__)((guard), (what))
#   define XR_ASSERT_FREE(guard, what) (guard).assert_free(what)
#   define XR_ASSERT_MAIN(what) ::xrJobs::AssertMainThreadStage(what)
#   define XR_ASSERT_NOT_DURING_RENDER(what)                                                                  \
        do                                                                                                    \
        {                                                                                                     \
            if (::Threading::RenderActive())                                                                  \
                ::Threading::PhaseViolation((what), "world write during render", __FILE__, __LINE__);        \
        } while (0)
#else
#   define XR_EXCLUSIVE(guard, what) ((void)0)
#   define XR_ASSERT_FREE(guard, what) ((void)0)
#   define XR_ASSERT_MAIN(what) ((void)0)
#   define XR_ASSERT_NOT_DURING_RENDER(what) ((void)0)
#endif
