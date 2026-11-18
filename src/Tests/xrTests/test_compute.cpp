// net1366 (doc/libs_plan.md 3b, C1): xrCompute - ЦП-путь как эталон. Результат по индексу не зависит ни от числа
// потоков, ни от размера куска; забор, исключение ядра, реестр с откатом на ЦП.
// net1368: тот же эталон на пути xrJobs (JobsCompute); без планировщика или в -jobs_serial вызов идёт на вызывающем.
#include "tests.h"

#include "Engine/xrCompute/Compute.hpp"
#include "Engine/xrCompute/JobsCompute.hpp"

#include <cstdint>
#include <string>
#include <vector>

using namespace xr::compute;

namespace
{
constexpr std::size_t kN = 50021; // простое: куски не делят счёт поровну

std::uint32_t kernel_value(std::size_t i)
{
    return std::uint32_t(i * 2654435761u) ^ std::uint32_t(i >> 3);
}

std::vector<std::uint32_t> serial_reference()
{
    std::vector<std::uint32_t> r(kN);
    for (std::size_t i = 0; i < kN; ++i)
        r[i] = kernel_value(i);
    return r;
}

// ядро: out[i] = f(i) на куске [b, e)
RangeFn fill_kernel(std::vector<std::uint32_t>& out)
{
    return [&out](std::size_t b, std::size_t e)
    {
        for (std::size_t i = b; i < e; ++i)
            out[i] = kernel_value(i);
    };
}

void throwing_kernel(std::size_t, std::size_t)
{
    throw 1;
}

constexpr std::size_t kGrains[] = { 0, 1, 7, 1000, kN + 5 };
} // namespace

TEST_CASE("xrCompute: ЦП = последовательный эталон при любых потоках и кусках")
{
    const std::vector<std::uint32_t> ref = serial_reference();
    for (unsigned threads : { 1u, 2u, 8u })
        for (std::size_t grain : kGrains)
        {
            CpuCompute cpu(threads);
            std::vector<std::uint32_t> out(kN, 0);
            CHECK(cpu.run(kN, grain, fill_kernel(out)));
            CHECK(out == ref);
        }
}

TEST_CASE("xrCompute: забор - готов после wait, пустой вызов готов сразу")
{
    CpuCompute cpu(4);
    std::vector<std::uint32_t> out(kN, 0);
    Fence f = cpu.dispatch(kN, 64, fill_kernel(out));
    f.wait();
    CHECK(f.ready());
    CHECK_FALSE(f.failed());
    CHECK(out == serial_reference());
    CHECK(cpu.dispatch(0, 1, fill_kernel(out)).ready());
}

TEST_CASE("xrCompute: исключение ядра - забор помечен, пул жив")
{
    CpuCompute cpu(3);
    Fence f = cpu.dispatch(10, 1, throwing_kernel);
    f.wait();
    CHECK(f.failed());
    std::vector<std::uint32_t> out(kN, 0);
    CHECK(cpu.run(kN, 0, fill_kernel(out)));
    CHECK(out == serial_reference());
}

TEST_CASE("xrCompute: реестр - выбор пути с откатом на ЦП")
{
    KernelRegistry r;
    r.add("k", Backend::Cpu, throwing_kernel);
    Backend chosen = Backend::Cuda;
    CHECK(r.pick("k", { Backend::Cuda, Backend::Gpu }, &chosen) != nullptr);
    CHECK(chosen == Backend::Cpu);
    CHECK(r.pick("нет такого", { Backend::Gpu }) == nullptr);
    CHECK(std::string(backend_name(Backend::Cuda)) == "cuda");
}

TEST_CASE("xrCompute: xrJobs = последовательный эталон при любых кусках")
{
    const std::vector<std::uint32_t> ref = serial_reference();
    JobsCompute jobs;
    CHECK(jobs.concurrency() >= 1);
    for (std::size_t grain : kGrains)
    {
        std::vector<std::uint32_t> out(kN, 0);
        CHECK(jobs.run(kN, grain, fill_kernel(out)));
        CHECK(out == ref);

        std::vector<std::uint32_t> out2(kN, 0);
        Fence f = jobs.dispatch(kN, grain, fill_kernel(out2));
        f.wait();
        CHECK(f.ready());
        CHECK(out2 == ref);
    }
}

TEST_CASE("xrCompute: xrJobs - исключение ядра помечает забор")
{
    JobsCompute jobs;
    Fence f = jobs.dispatch(10, 1, throwing_kernel);
    f.wait();
    CHECK(f.failed());
    std::vector<std::uint32_t> out(kN, 0);
    CHECK(jobs.dispatch(0, 1, fill_kernel(out)).ready());
}
