#ifndef FLANN_BENCHMARK_COMMON_H_
#define FLANN_BENCHMARK_COMMON_H_

#include <benchmark/benchmark.h>

#include <flann/algorithms/dist.h>
#include <flann/algorithms/dpcpp/kdtree_dpcpp_3d_index.h>
#include <flann/algorithms/kdtree_single_index.h>
#include <sycl/sycl.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <vector>

namespace flann_benchmark
{
constexpr std::size_t dimensions = 3;
constexpr int leaf_max_size = 64;
constexpr float coordinate_extent = 2000.0f;
constexpr std::size_t stream_frame_count = 4;

std::vector<float> make_points(std::size_t count, std::uint32_t seed);
std::vector<std::vector<float>> make_stream_frames(std::size_t count);
flann::Matrix<float> as_matrix(std::vector<float> &points);

struct SearchOutput
{
    SearchOutput(std::size_t query_count, std::size_t neighbor_count);

    std::vector<int> indices;
    std::vector<float> distances;
    flann::Matrix<int> index_matrix;
    flann::Matrix<float> distance_matrix;
};

struct RadiusOutput
{
    std::vector<std::vector<int>> indices;
    std::vector<std::vector<float>> distances;
};

template <typename T> class SharedUsmBuffer
{
  public:
    SharedUsmBuffer(std::size_t size, sycl::queue &queue)
        : data_(sycl::malloc_shared<T>(size, queue)), queue_(queue)
    {
        if (data_ == nullptr)
            throw std::bad_alloc();
    }

    ~SharedUsmBuffer() { sycl::free(data_, queue_); }

    SharedUsmBuffer(const SharedUsmBuffer &) = delete;
    SharedUsmBuffer &operator=(const SharedUsmBuffer &) = delete;

    T *data() const { return data_; }

  private:
    T *data_;
    sycl::queue &queue_;
};

using Distance = flann::L2<float>;
using CpuIndex = flann::KDTreeSingleIndex<Distance>;
using OneAPIIndex = flann::KDTreeOneAPI3dIndex<Distance>;

std::unique_ptr<CpuIndex> make_cpu_index(flann::Matrix<float> dataset);
std::unique_ptr<OneAPIIndex> make_oneapi_index(flann::Matrix<float> dataset);
std::unique_ptr<OneAPIIndex> make_oneapi_index(flann::Matrix<float> dataset, sycl::queue &queue);
void verify_results(const SearchOutput &expected, const SearchOutput &actual);
void verify_radius_results(const RadiusOutput &expected, const RadiusOutput &actual);
float radius_for_density(std::size_t dataset_size, std::size_t max_neighbors);
void set_radius_counters(benchmark::State &state, std::size_t dataset_size, std::size_t query_count,
                         std::size_t max_neighbors, float radius);
void set_search_counters(benchmark::State &state, std::size_t dataset_size, std::size_t query_count,
                         std::size_t neighbor_count);
void set_pipeline_counters(benchmark::State &state, std::size_t point_count,
                           std::size_t neighbor_count, double ingest_seconds, double build_seconds,
                           double search_seconds, double teardown_seconds);
void set_reuse_counters(benchmark::State &state, std::size_t dataset_size, std::size_t query_count,
                        std::size_t neighbor_count, std::size_t reuse_count, double ingest_seconds,
                        double build_seconds, double search_seconds, double teardown_seconds);
} // namespace flann_benchmark

#endif