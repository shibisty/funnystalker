#pragma once
// net1368 (doc/libs_plan.md 3b, C1): ICompute поверх xrJobs (TaskManager) - ЦП-путь движка. Те же ядра (RangeFn), что у
// CpuCompute инструментов, но куски исполняют рабочие потоки движка: нет второго пула, учтены -jobs_serial и приоритеты T7.
// Заголовок включает только код движка (xrCore); в xrAssetsBuild и других инструментах без движка - Compute.hpp.
#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/Threading/ParallelFor.hpp"
#include "Engine/xrCompute/Compute.hpp"

namespace xr::compute
{
class JobsCompute final : public ICompute
{
public:
    Backend backend() const override { return Backend::Cpu; }
    bool available() const override { return true; }
    unsigned concurrency() const override
    {
        // без планировщика или в -jobs_serial: один поток (вызывающий)
        return TaskScheduler ? unsigned(std::max<size_t>(1, TaskScheduler->GetWorkersCount())) : 1u;
    }

    Fence dispatch(std::size_t count, std::size_t grain, RangeFn fn) override
    {
        if (!count || !fn)
            return {};
        Fence f = Fence::pending(count); // единицы - элементы: листья дерева задач вычитают свой размер
        if (!TaskScheduler || TaskManager::IsSerial())
        {
            invoke(f, fn, 0, count); // нет рабочих: исполняет тот, кто поставил
            return f;
        }
        if (!grain)
            grain = std::max<std::size_t>(1, count / (std::size_t(concurrency()) * 4));
        // функтор задачи xrJobs - не больше ~40 байт (Task::USER_DATA_SIZE): всё общее - за одним shared_ptr
        struct Ctx
        {
            RangeFn fn;
            Fence f;
        };
        auto ctx = std::make_shared<Ctx>(Ctx{ std::move(fn), f });
        xr_parallel_for(TaskRange<size_t>(0, count, grain), false, [ctx](const TaskRange<size_t>& r) {
            invoke(ctx->f, ctx->fn, r.begin(), r.end());
        });
        return f;
    }

    // блокирующий вызов: Wait() планировщика помогает исполнять задачи, а не простаивает
    bool run(std::size_t count, std::size_t grain, RangeFn fn) override
    {
        Fence f = dispatch(count, grain, std::move(fn));
        if (TaskScheduler && !f.ready())
        {
            while (!f.ready())
                if (!TaskScheduler->ExecuteOneTask())
                    std::this_thread::yield();
        }
        f.wait();
        return !f.failed();
    }

private:
    static void invoke(const Fence& f, const RangeFn& fn, std::size_t b, std::size_t e)
    {
        try
        {
            fn(b, e);
        }
        catch (...)
        {
            f.fail();
        }
        f.complete(e - b);
    }
};

// Общий путь движка
inline JobsCompute& jobs()
{
    static JobsCompute inst;
    return inst;
}
} // namespace xr::compute
