// net1366 (doc/libs_plan.md 3b, C1): xrCompute - ЦП-путь как эталон. Результат по индексу не зависит ни от числа
// потоков, ни от размера куска; забор, исключение ядра, реестр с откатом на ЦП.
#include "tests.h"

#include "Engine/xrCompute/Compute.hpp"

#include <cstdint>
#include <vector>

using namespace xr::compute;

namespace
{
constexpr std::size_t kN = 50021; // простое: куски не делят счёт поровну

std::uint32_t kernel_value(std::size_t i) { return std::uint32_t(i * 2654435761u) ^ std::uint32_t(i >> 3); }

std::vector<std::uint32_t> serial_reference()
{
    std::vector<std::uint32_t> r(kN);
    for (std::size_t i = 0; i < kN; ++i)
        r[i] = kernel_value(i);
    return r;
}
} // namespace

TEST_CASE("xrCompute: ЦП = последовательный эталон при любых потоках и кусках")
{
    const std::vector<std::uint32_t> ref = serial_reference();
    for (unsigned threads : { 1u, 2u, 8u })
        for (std::size_t grain : { std::size_t(0), std::size_t(1), std::size_t(7), std::size_t(1000), kN + 5 })
        {
            CpuCompute cpu(threads);
            std::vector<std::uint32_t> out(kN, 0);
            CHECK(cpu.run(kN, grain, [&](std::size_t b, std::size_t e) {
                for (std::size_t i = b; i < e; ++i)
                    out[i] = kernel_value(i);
            }));
            CHECK(out == ref);
        }
}

TEST_CASE("xrCompute: забор - готов после wait, пустой вызов готов сразу")
{
    CpuCompute cpu(4);
    std::vector<std::uint32_t> out(kN, 0);
    Fence f = cpu.dispatch(kN, 64, [&](std::size_t b, std::size_t e) {
        for (std::size_t i = b; i < e; ++i)
            out[i] = kernel_value(i);
    });
    f.wait();
    CHECK(f.ready());
    CHECK_FALSE(f.failed());
    CHECK(out == serial_reference());
    CHECK(cpu.dispatch(0, 1, [](std::size_t, std::size_t) {}).ready());
}

TEST_CASE("xrCompute: исключение ядра - забор помечен, пул жив")
{
    CpuCompute cpu(3);
    Fence f = cpu.dispatch(10, 1, [](std::size_t, std::size_t) { throw 1; });
    f.wait();
    CHECK(f.failed());
    std::size_t sum = 0;
    CHECK(cpu.run(1, 1, [&](std::size_t b, std::size_t e) { sum = e - b; }));
    CHECK(sum == 1);
}

TEST_CASE("xrCompute: реестр - выбор пути с откатом на ЦП")
{
    KernelRegistry r;
    r.add("k", Backend::Cpu, [](std::size_t, std::size_t) {});
    Backend chosen = Backend::Cuda;
    CHECK(r.pick("k", { Backend::Cuda, Backend::Gpu }, &chosen) != nullptr);
    CHECK(chosen == Backend::Cpu);
    CHECK(r.pick("нет такого", { Backend::Gpu }) == nullptr);
    CHECK(std::string(backend_name(Backend::Cuda)) == "cuda");
}
