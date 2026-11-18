#pragma once
// net1366 (doc/libs_plan.md 3b, C1): xrCompute - единая точка «тяжёлого вычисления» с несколькими путями исполнения.
// C1: контракт (ICompute, Fence, реестр ядер) и ЦП-путь (эталон). GPU через Diligent - C2, CUDA - C3, диспетчер - C4.
// Заголовок без зависимостей (только std): его берут xrAssetsBuild (без движка), xrTests, движок.
//
// Правила (3b): ядро - функция по диапазону индексов [begin, end); результат пишется по индексу, поэтому он не
// зависит ни от числа потоков, ни от размера куска (проверяет xrTests: ЦП-эталон = последовательный проход).
// Вызов асинхронный (Fence); блокирующий run() - то же самое с ожиданием, вызывающий поток сам берёт куски.
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace xr::compute
{
enum class Backend : std::uint8_t
{
    Cpu,
    Gpu,  // HLSL compute через Diligent (C2)
    Cuda, // драйверный API (C3)
    Hip,  // только интерфейс (C5)
};

inline const char* backend_name(Backend b)
{
    switch (b)
    {
    case Backend::Cpu: return "cpu";
    case Backend::Gpu: return "gpu";
    case Backend::Cuda: return "cuda";
    case Backend::Hip: return "hip";
    }
    return "?";
}

// Ядро ЦП: обработать индексы [begin, end). Вызывается из разных потоков на непересекающихся диапазонах.
using RangeFn = std::function<void(std::size_t begin, std::size_t end)>;

// Забор: результат асинхронного вызова. Копируется (общее состояние).
class Fence
{
public:
    Fence() = default; // пустой забор - уже готов
    bool ready() const { return !s_ || s_->left.load(std::memory_order_acquire) == 0; }
    void wait() const
    {
        if (!s_)
            return;
        std::unique_lock<std::mutex> lk(s_->m);
        s_->cv.wait(lk, [&] { return s_->left.load(std::memory_order_acquire) == 0; });
    }
    bool failed() const { return s_ && s_->failed.load(std::memory_order_acquire); }

    // Для путей исполнения (ЦП, xrJobs, позже GPU/CUDA): забор на `units` единиц работы (кусков или элементов);
    // каждый путь вызывает complete(n) по мере готовности, fail() - если ядро бросило исключение.
    static Fence pending(std::size_t units)
    {
        Fence f;
        if (units)
        {
            f.s_ = std::make_shared<State>();
            f.s_->left.store(units, std::memory_order_release);
        }
        return f;
    }
    void complete(std::size_t units = 1) const
    {
        if (s_ && s_->left.fetch_sub(units, std::memory_order_acq_rel) == units)
        {
            std::lock_guard<std::mutex> lk(s_->m);
            s_->cv.notify_all();
        }
    }
    void fail() const
    {
        if (s_)
            s_->failed.store(true, std::memory_order_release);
    }

private:
    friend class CpuCompute;
    struct State
    {
        std::atomic<std::size_t> left{0}; // непройденных кусков
        std::atomic<bool> failed{false};  // ядро бросило исключение
        std::mutex m;
        std::condition_variable cv;
    };
    std::shared_ptr<State> s_;
};

class ICompute
{
public:
    virtual ~ICompute() = default;
    virtual Backend backend() const = 0;
    virtual bool available() const = 0;
    virtual unsigned concurrency() const = 0;
    // count индексов кусками по grain (0 - подобрать); ждать не нужно - см. Fence
    virtual Fence dispatch(std::size_t count, std::size_t grain, RangeFn fn) = 0;
    // то же с ожиданием; false - ядро бросило исключение
    virtual bool run(std::size_t count, std::size_t grain, RangeFn fn)
    {
        Fence f = dispatch(count, grain, std::move(fn));
        f.wait();
        return !f.failed();
    }
};

// ЦП-путь: свой пул потоков. Движок может поставить поверх xrJobs (тот же ICompute) - C1, шаг интеграции.
class CpuCompute final : public ICompute
{
public:
    explicit CpuCompute(unsigned threads = 0)
    {
        n_ = threads ? threads : std::max(1u, std::thread::hardware_concurrency());
        for (unsigned i = 0; i < std::max(1u, n_ - 1); ++i) // n-1 рабочих (не меньше одного): n-й - вызывающий в run()
            workers_.emplace_back([this] { loop(); });
    }
    ~CpuCompute() override
    {
        {
            std::lock_guard<std::mutex> lk(qm_);
            stop_ = true;
        }
        qcv_.notify_all();
        for (std::thread& t : workers_)
            t.join();
    }
    CpuCompute(const CpuCompute&) = delete;
    CpuCompute& operator=(const CpuCompute&) = delete;

    Backend backend() const override { return Backend::Cpu; }
    bool available() const override { return true; }
    unsigned concurrency() const override { return n_; }

    Fence dispatch(std::size_t count, std::size_t grain, RangeFn fn) override
    {
        Fence f;
        if (!count || !fn)
            return f;
        if (!grain)
            grain = std::max<std::size_t>(1, count / (std::size_t(n_) * 4));
        auto job = std::make_shared<Job>();
        job->count = count;
        job->grain = grain;
        job->fn = std::move(fn);
        job->chunks = (count + grain - 1) / grain;
        f.s_ = std::make_shared<Fence::State>();
        f.s_->left.store(job->chunks, std::memory_order_release);
        job->st = f.s_;
        {
            std::lock_guard<std::mutex> lk(qm_);
            queue_.push_back(job);
        }
        qcv_.notify_all();
        return f;
    }

    // Блокирующий вызов: вызывающий поток тоже берёт куски (нет взаимной блокировки из потока пула).
    bool run(std::size_t count, std::size_t grain, RangeFn fn) override { return run_here(count, grain, std::move(fn)); }
    bool run_here(std::size_t count, std::size_t grain, RangeFn fn)
    {
        Fence f = dispatch(count, grain, std::move(fn));
        if (f.s_)
            help(f);
        f.wait();
        return !f.failed();
    }

private:
    struct Job
    {
        std::size_t count{}, grain{}, chunks{};
        RangeFn fn;
        std::atomic<std::size_t> next{0};
        std::shared_ptr<Fence::State> st;
    };

    static void work(Job& j)
    {
        for (;;)
        {
            const std::size_t c = j.next.fetch_add(1, std::memory_order_relaxed);
            if (c >= j.chunks)
                return;
            const std::size_t b = c * j.grain, e = std::min(b + j.grain, j.count);
            try
            {
                j.fn(b, e);
            }
            catch (...)
            {
                j.st->failed.store(true, std::memory_order_release);
            }
            if (j.st->left.fetch_sub(1, std::memory_order_acq_rel) == 1)
            {
                std::lock_guard<std::mutex> lk(j.st->m);
                j.st->cv.notify_all();
            }
        }
    }

    void loop()
    {
        for (;;)
        {
            std::shared_ptr<Job> j;
            {
                std::unique_lock<std::mutex> lk(qm_);
                qcv_.wait(lk, [&] { return stop_ || !queue_.empty(); });
                if (stop_ && queue_.empty())
                    return;
                j = queue_.front();
                if (j->next.load(std::memory_order_relaxed) >= j->chunks)
                {
                    queue_.erase(queue_.begin()); // все куски разобраны
                    continue;
                }
            }
            work(*j);
        }
    }

    // вызывающий берёт куски последнего задания этого забора
    void help(const Fence& f)
    {
        std::shared_ptr<Job> j;
        {
            std::lock_guard<std::mutex> lk(qm_);
            for (auto& q : queue_)
                if (q->st == f.s_)
                    j = q;
        }
        if (j)
        {
            work(*j);
            std::lock_guard<std::mutex> lk(qm_);
            queue_.erase(std::remove(queue_.begin(), queue_.end(), j), queue_.end());
        }
    }

    unsigned n_{1};
    std::vector<std::thread> workers_;
    std::mutex qm_;
    std::condition_variable qcv_;
    std::vector<std::shared_ptr<Job>> queue_;
    bool stop_{};
};

// Общий ЦП-путь процесса (по числу ядер); инструменты и тесты могут завести свой CpuCompute.
inline CpuCompute& cpu()
{
    static CpuCompute inst;
    return inst;
}

// Реестр ядер: имя + путь -> реализация. Выбор пути (по замеру) - C4; сейчас - первый доступный из списка.
class KernelRegistry
{
public:
    void add(const std::string& name, Backend b, RangeFn fn) { items_.push_back({name, b, std::move(fn)}); }
    const RangeFn* find(const std::string& name, Backend b) const
    {
        for (const Item& i : items_)
            if (i.b == b && i.name == name)
                return &i.fn;
        return nullptr;
    }
    // первый путь из preferred, где ядро есть; Cpu добавляется последним (откат)
    const RangeFn* pick(const std::string& name, const std::vector<Backend>& preferred, Backend* chosen = nullptr) const
    {
        for (Backend b : preferred)
            if (const RangeFn* f = find(name, b))
            {
                if (chosen)
                    *chosen = b;
                return f;
            }
        if (chosen)
            *chosen = Backend::Cpu;
        return find(name, Backend::Cpu);
    }

private:
    struct Item
    {
        std::string name;
        Backend b;
        RangeFn fn;
    };
    std::vector<Item> items_;
};
} // namespace xr::compute
