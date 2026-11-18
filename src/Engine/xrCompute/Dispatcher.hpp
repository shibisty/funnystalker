#pragma once
// net1370 (doc/libs_plan.md 3b, C4): диспетчер xrCompute - выбор пути исполнения ЦП / GPU для поточных ядер (элемент ->
// элемент) по микрозамеру при первом использовании, кэш выбора, откат, журнал. Заголовок без зависимостей (только std).
//
// Правила (3b): выбор - при первом вызове (не по кадрам); GPU берётся, только если он заметно быстрее (запас
// kGpuMargin) и его результат совпал с ЦП-эталоном по `same`; любой отказ GPU - откат на ЦП, результат не теряется.
// Режимы: Auto - по замеру; Cpu - всегда ЦП; Gpu - GPU, при отказе ЦП. Ключ кэша: устройство | ядро | класс размера -
// смена видеокарты или драйвера (device_tag) выбор обнуляет.
#include "Engine/xrCompute/Compute.hpp"
#include "Engine/xrCompute/gpu/GpuApi.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace xr::compute
{
enum class Mode : std::uint8_t
{
    Auto,
    Cpu,
    Gpu,
};

inline const char* mode_name(Mode m)
{
    switch (m)
    {
    case Mode::Auto: return "auto";
    case Mode::Cpu: return "cpu";
    case Mode::Gpu: return "gpu";
    }
    return "?";
}

inline bool parse_mode(const std::string& s, Mode& out)
{
    if (s == "auto")
        out = Mode::Auto;
    else if (s == "cpu")
        out = Mode::Cpu;
    else if (s == "gpu")
        out = Mode::Gpu;
    else
        return false;
    return true;
}

// Поточное ядро: элемент in_stride байт -> элемент out_stride байт, у каждой реализации - одинаковый результат.
struct StreamKernel
{
    std::string name;
    std::uint32_t in_stride{};
    std::uint32_t out_stride{};
    // ЦП: обработать элементы [b, e); пишет по индексу (требование xrCompute - результат не зависит от разбиения на куски)
    std::function<void(const void* in, void* out, std::size_t b, std::size_t e)> cpu;
    GpuKernelSource gpu; // hlsl пусто - GPU-версии нет
    // совпадение результата GPU с ЦП (допуск - здесь); не задано - побайтно
    std::function<bool(const void* cpu_out, const void* gpu_out, std::size_t count)> same;
};

class Dispatcher
{
public:
    // Вход измерения: размер выборки, число замеров (берётся наименьшее), запас GPU против ЦП
    static constexpr std::size_t kSampleMax = std::size_t(1) << 16;
    static constexpr int kRepeats = 2;
    static constexpr double kGpuMargin = 1.25;

    explicit Dispatcher(ICompute& cpu, IGpuCompute* gpu = nullptr) : cpu_(cpu), gpu_(gpu) {}

    void set_mode(Mode m) { mode_ = m; }
    Mode mode() const { return mode_; }
    void set_device_tag(std::string tag) { tag_ = std::move(tag); }
    void set_clock(std::function<double()> clock) { clock_ = std::move(clock); } // секунды; для тестов
    void set_log(std::function<void(const std::string&)> log) { log_ = std::move(log); }

    Backend last_backend() const { return last_; }

    // false - не удалось ни на одном пути
    bool run(const StreamKernel& k, const void* in, std::size_t count, void* out)
    {
        if (!count || !k.cpu || !in || !out || !k.in_stride || !k.out_stride)
            return false;
        const bool gpu_possible = gpu_usable(k);
        if (mode_ == Mode::Cpu || !gpu_possible)
        {
            if (mode_ == Mode::Gpu && !gpu_possible)
                note(k.name + ": gpu requested but unavailable - cpu");
            return run_cpu(k, in, count, out);
        }
        if (mode_ == Mode::Gpu)
            return run_gpu(k, in, count, out) || fallback(k, in, count, out);
        // Auto
        Entry& e = entry_for(k, in, count);
        if (e.chosen == Backend::Gpu)
            return run_gpu(k, in, count, out) || fallback(k, in, count, out);
        return run_cpu(k, in, count, out);
    }

    // кэш выбора в текст (строка на запись) и обратно - вызывающий хранит его где хочет (конфигурация, user.ltx)
    std::string serialize() const
    {
        std::ostringstream os;
        for (const auto& kv : cache_)
            os << kv.first << '\t' << (kv.second.chosen == Backend::Gpu ? "gpu" : "cpu") << '\t' << kv.second.cpu_s << '\t' << kv.second.gpu_s << '\t'
               << (kv.second.rejected ? 1 : 0) << '\n';
        return os.str();
    }
    bool deserialize(const std::string& text)
    {
        std::map<std::string, Entry> loaded;
        std::istringstream is(text);
        std::string line;
        while (std::getline(is, line))
        {
            if (line.empty())
                continue;
            std::vector<std::string> f;
            std::size_t from = 0;
            for (;;)
            {
                const std::size_t t = line.find('\t', from);
                f.push_back(line.substr(from, t == std::string::npos ? std::string::npos : t - from));
                if (t == std::string::npos)
                    break;
                from = t + 1;
            }
            if (f.size() != 5 || (f[1] != "cpu" && f[1] != "gpu"))
                return false;
            Entry e;
            e.chosen = f[1] == "gpu" ? Backend::Gpu : Backend::Cpu;
            e.cpu_s = std::atof(f[2].c_str());
            e.gpu_s = std::atof(f[3].c_str());
            e.rejected = f[4] == "1";
            loaded[f[0]] = e;
        }
        for (auto& kv : loaded)
            cache_[kv.first] = kv.second;
        return true;
    }
    void clear_cache() { cache_.clear(); }
    std::size_t cache_size() const { return cache_.size(); }

private:
    struct Entry
    {
        Backend chosen{ Backend::Cpu };
        double cpu_s{}, gpu_s{};
        bool rejected{}; // GPU не прошёл сверку с ЦП
    };

    bool gpu_usable(const StreamKernel& k) const { return gpu_ && gpu_->available() && !k.gpu.hlsl.empty(); }

    static int size_class(std::size_t count)
    {
        if (count < 1024)
            return 0;
        if (count < 16384)
            return 1;
        if (count < 262144)
            return 2;
        return 3;
    }

    std::string key_of(const StreamKernel& k, std::size_t count) const { return tag_ + "|" + k.name + "|" + std::to_string(size_class(count)); }

    double now() const
    {
        if (clock_)
            return clock_();
        using clk = std::chrono::steady_clock;
        return std::chrono::duration<double>(clk::now().time_since_epoch()).count();
    }

    void note(const std::string& s) const
    {
        if (log_)
            log_(s);
    }

    bool run_cpu(const StreamKernel& k, const void* in, std::size_t count, void* out)
    {
        const bool ok = cpu_.run(count, 0, [&k, in, out](std::size_t b, std::size_t e) { k.cpu(in, out, b, e); });
        if (ok)
            last_ = Backend::Cpu;
        return ok;
    }

    bool run_gpu(const StreamKernel& k, const void* in, std::size_t count, void* out)
    {
        if (!gpu_->run(k.gpu, in, k.in_stride, count, out, k.out_stride))
        {
            note(k.name + ": gpu failed (" + gpu_->last_error() + ")");
            return false;
        }
        last_ = Backend::Gpu;
        return true;
    }

    bool fallback(const StreamKernel& k, const void* in, std::size_t count, void* out)
    {
        note(k.name + ": fallback to cpu");
        return run_cpu(k, in, count, out);
    }

    Entry& entry_for(const StreamKernel& k, const void* in, std::size_t count)
    {
        const std::string key = key_of(k, count);
        auto it = cache_.find(key);
        if (it != cache_.end())
            return it->second;
        return cache_[key] = calibrate(k, in, count, key);
    }

    Entry calibrate(const StreamKernel& k, const void* in, std::size_t count, const std::string& key)
    {
        Entry e;
        const std::size_t n = count < kSampleMax ? count : kSampleMax;
        std::vector<unsigned char> cpu_out(n * k.out_stride), gpu_out(n * k.out_stride);
        e.cpu_s = best_of([&] { return run_cpu(k, in, n, cpu_out.data()); });
        // прогрев GPU (компиляция ядра, первое выделение) - не в замере
        bool gpu_ok = gpu_->run(k.gpu, in, k.in_stride, n, gpu_out.data(), k.out_stride);
        if (gpu_ok)
            e.gpu_s = best_of([&] { return gpu_->run(k.gpu, in, k.in_stride, n, gpu_out.data(), k.out_stride); });
        if (!gpu_ok)
        {
            e.rejected = true;
            note(k.name + ": calibration - gpu failed (" + gpu_->last_error() + "), cpu");
        }
        else if (!(k.same ? k.same(cpu_out.data(), gpu_out.data(), n) : std::memcmp(cpu_out.data(), gpu_out.data(), cpu_out.size()) == 0))
        {
            e.rejected = true;
            note(k.name + ": calibration - gpu result differs from cpu reference, gpu rejected");
        }
        e.chosen = (!e.rejected && e.gpu_s * kGpuMargin < e.cpu_s) ? Backend::Gpu : Backend::Cpu;
        std::ostringstream os;
        os << key << ": cpu " << e.cpu_s * 1000.0 << " ms, gpu " << (e.rejected ? -1.0 : e.gpu_s * 1000.0) << " ms (sample " << n << ") -> "
           << backend_name(e.chosen);
        note(os.str());
        return e;
    }

    template <class F>
    double best_of(F&& f)
    {
        double best = 0.0;
        for (int i = 0; i < kRepeats; ++i)
        {
            const double t0 = now();
            f();
            const double dt = now() - t0;
            if (i == 0 || dt < best)
                best = dt;
        }
        return best;
    }

    ICompute& cpu_;
    IGpuCompute* gpu_{};
    Mode mode_{ Mode::Auto };
    std::string tag_{ "default" };
    std::function<double()> clock_;
    std::function<void(const std::string&)> log_;
    std::map<std::string, Entry> cache_;
    Backend last_{ Backend::Cpu };
};
} // namespace xr::compute
