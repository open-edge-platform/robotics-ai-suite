#include "benchmark_common.h"

#include <cstdint>

namespace
{
using namespace flann_benchmark;

void cpu_build(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    auto dataset_storage = make_points(dataset_size, 0x4f1a2b3cU);
    auto dataset = as_matrix(dataset_storage);

    for (auto _ : state)
    {
        auto index = make_cpu_index(dataset);
        benchmark::DoNotOptimize(index.get());
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(dataset_size));
}

void oneapi_build(benchmark::State &state)
{
    const auto dataset_size = static_cast<std::size_t>(state.range(0));
    auto dataset_storage = make_points(dataset_size, 0x4f1a2b3cU);
    auto dataset = as_matrix(dataset_storage);

    for (auto _ : state)
    {
        auto index = make_oneapi_index(dataset);
        benchmark::DoNotOptimize(index.get());
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(dataset_size));
}

void build_arguments(benchmark::Benchmark *benchmark)
{
    for (const std::int64_t dataset_size : {10000, 100000, 1000000})
        benchmark->Arg(dataset_size);
}
} // namespace

BENCHMARK(cpu_build)->Apply(build_arguments)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK(oneapi_build)->Apply(build_arguments)->UseRealTime()->Unit(benchmark::kMillisecond);