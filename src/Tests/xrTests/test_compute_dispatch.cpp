// net1370 (doc/libs_plan.md 3b, C4): диспетчер xrCompute - выбор пути по микрозамеру, кэш, сверка GPU с ЦП, откат, режимы.
// GPU подставной (считает на ЦП, время - по условным часам), поэтому тест не зависит ни от железа, ни от скорости машины.
#include "tests.h"

#include "Engine/xrCompute/Dispatcher.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

using namespace xr::compute;

namespace
{
double g_clock = 0.0;    // условные часы, секунды
double g_cpu_cost = 0.0; // сколько стоит ЦП-проход (прибавляется куском, начинающимся с 0)

void triple_cpu(const void* in, void* out, std::size_t b, std::size_t e)
{
    for (std::size_t i = b; i < e; ++i)
        static_cast<std::uint32_t*>(out)[i] = static_cast<const std::uint32_t*>(in)[i] * 3u;
    if (b == 0)
        g_clock += g_cpu_cost;
}

double fake_clock()
{
    return g_clock;
}

std::vector<std::string> g_log;

void log_line(const std::string& s)
{
    g_log.push_back(s);
}

struct FakeGpu final : IGpuCompute
{
    bool present = true;
    bool wrong = false; // результат отличается от ЦП
    bool fail = false;  // run возвращает false
    double cost = 0.001;
    int runs = 0;
    std::string err;

    bool available() const override
    {
        return present;
    }

    bool run(const GpuKernelSource&, const void* in, std::uint32_t, std::size_t count, void* out, std::uint32_t) override
    {
        ++runs;
        if (fail)
        {
            err = "boom";
            return false;
        }
        g_clock += cost;
        for (std::size_t i = 0; i < count; ++i)
            static_cast<std::uint32_t*>(out)[i] = static_cast<const std::uint32_t*>(in)[i] * 3u + (wrong ? 1u : 0u);
        return true;
    }

    const std::string& last_error() const override
    {
        return err;
    }
};

StreamKernel make_kernel()
{
    StreamKernel k;
    k.name = "triple";
    k.in_stride = 4;
    k.out_stride = 4;
    k.cpu = triple_cpu;
    k.gpu.name = "triple";
    k.gpu.hlsl = "// fake";
    return k;
}

struct Data
{
    std::vector<std::uint32_t> in, out;

    explicit Data(std::size_t n) : in(n), out(n, 0)
    {
        for (std::size_t i = 0; i < n; ++i)
            in[i] = std::uint32_t(i);
    }

    bool correct() const
    {
        for (std::size_t i = 0; i < in.size(); ++i)
            if (out[i] != in[i] * 3u)
                return false;
        return true;
    }
};

void setup(double cpu_cost)
{
    g_clock = 0.0;
    g_cpu_cost = cpu_cost;
}
} // namespace

TEST_CASE("xrCompute диспетчер: GPU быстрее с запасом - выбирается GPU, выбор кэшируется")
{
    setup(0.002);
    CpuCompute cpu(2);
    FakeGpu gpu;
    gpu.cost = 0.0005;
    Dispatcher d(cpu, &gpu);
    d.set_clock(fake_clock);
    const StreamKernel k = make_kernel();
    Data data(5000);
    CHECK(d.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(d.last_backend() == Backend::Gpu);
    CHECK(data.correct());
    const int after_calibration = gpu.runs;
    CHECK(d.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(gpu.runs == after_calibration + 1); // без повторной калибровки
    CHECK(d.cache_size() == 1);
}

TEST_CASE("xrCompute диспетчер: GPU медленнее или впритык - остаётся ЦП")
{
    setup(0.002);
    CpuCompute cpu(2);
    FakeGpu gpu;
    gpu.cost = 0.01; // дороже ЦП
    Dispatcher slow(cpu, &gpu);
    slow.set_clock(fake_clock);
    const StreamKernel k = make_kernel();
    Data data(5000);
    CHECK(slow.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(slow.last_backend() == Backend::Cpu);
    CHECK(data.correct());

    gpu.cost = 0.0018; // быстрее, но без запаса 1,25x
    Dispatcher close(cpu, &gpu);
    close.set_clock(fake_clock);
    CHECK(close.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(close.last_backend() == Backend::Cpu);
}

TEST_CASE("xrCompute диспетчер: результат GPU не совпал с ЦП - GPU отклонён, результат верный")
{
    setup(0.002);
    CpuCompute cpu(2);
    FakeGpu gpu;
    gpu.cost = 0.0005;
    gpu.wrong = true;
    Dispatcher d(cpu, &gpu);
    d.set_clock(fake_clock);
    g_log.clear();
    d.set_log(log_line);
    const StreamKernel k = make_kernel();
    Data data(5000);
    CHECK(d.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(d.last_backend() == Backend::Cpu);
    CHECK(data.correct());
    bool said = false;
    for (const std::string& s : g_log)
        said = said || s.find("rejected") != std::string::npos;
    CHECK(said);
}

TEST_CASE("xrCompute диспетчер: режимы cpu и gpu, отказ GPU - откат на ЦП")
{
    setup(0.002);
    CpuCompute cpu(2);
    FakeGpu gpu;
    Dispatcher d(cpu, &gpu);
    d.set_clock(fake_clock);
    const StreamKernel k = make_kernel();
    Data data(5000);

    d.set_mode(Mode::Cpu);
    CHECK(d.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(gpu.runs == 0); // режим cpu GPU не трогает
    CHECK(data.correct());

    d.set_mode(Mode::Gpu);
    gpu.fail = true;
    std::fill(data.out.begin(), data.out.end(), 0u);
    CHECK(d.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(d.last_backend() == Backend::Cpu);
    CHECK(data.correct());

    gpu.fail = false;
    CHECK(d.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(d.last_backend() == Backend::Gpu);

    gpu.present = false; // GPU пропал - Auto и Gpu идут на ЦП
    CHECK(d.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(d.last_backend() == Backend::Cpu);
}

TEST_CASE("xrCompute диспетчер: кэш выбора - текст туда и обратно, чужой формат отвергается")
{
    setup(0.002);
    CpuCompute cpu(2);
    FakeGpu gpu;
    gpu.cost = 0.0005;
    Dispatcher d(cpu, &gpu);
    d.set_clock(fake_clock);
    d.set_device_tag("RTX 2070|535.00");
    const StreamKernel k = make_kernel();
    Data data(5000);
    CHECK(d.run(k, data.in.data(), data.in.size(), data.out.data()));
    const std::string saved = d.serialize();
    CHECK(saved.find("RTX 2070|535.00|triple|1") != std::string::npos);

    // загруженный выбор работает без калибровки
    Dispatcher d2(cpu, &gpu);
    d2.set_clock(fake_clock);
    d2.set_device_tag("RTX 2070|535.00");
    CHECK(d2.deserialize(saved));
    const int before = gpu.runs;
    CHECK(d2.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(d2.last_backend() == Backend::Gpu);
    CHECK(gpu.runs == before + 1);

    // другая видеокарта - выбор не подходит, идёт новая калибровка
    Dispatcher d3(cpu, &gpu);
    d3.set_clock(fake_clock);
    d3.set_device_tag("Radeon|24.1");
    CHECK(d3.deserialize(saved));
    CHECK(d3.run(k, data.in.data(), data.in.size(), data.out.data()));
    CHECK(d3.cache_size() == 2);

    CHECK_FALSE(d3.deserialize("мусор без табуляций\n"));
    Mode m = Mode::Cpu;
    CHECK(parse_mode("auto", m));
    CHECK(m == Mode::Auto);
    CHECK_FALSE(parse_mode("cuda", m));
}
