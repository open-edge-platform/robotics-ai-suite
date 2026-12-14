#ifndef FLANNTEST_DP_COMMON_H_
#define FLANNTEST_DP_COMMON_H_

#include <gtest/gtest.h>

#include <flann/algorithms/dist.h>
#include <flann/algorithms/dpcpp/kdtree_dpcpp_3d_index.h>
#include <flann/algorithms/kdtree_single_index.h>
#include <sycl/sycl.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <new>
#include <vector>

namespace flanntest_dp
{
constexpr std::size_t dimensions = 3;
using Distance = flann::L2<float>;
using CpuIndex = flann::KDTreeSingleIndex<Distance>;
using OneAPIIndex = flann::KDTreeOneAPI3dIndex<Distance>;
using OneAPIMetrics = ::testing::Types<flann::L2<float>, flann::L2_Simple<float>, flann::L1<float>>;

template <typename Metric> using CpuIndexFor = flann::KDTreeSingleIndex<Metric>;
template <typename Metric> using OneAPIIndexFor = flann::KDTreeOneAPI3dIndex<Metric>;

template <typename T> class SharedUsmBuffer
{
  public:
    SharedUsmBuffer(std::size_t size, sycl::queue &queue)
        : data_(sycl::malloc_shared<T>(size, queue)), queue_(queue)
    {
        if (!data_)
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

inline std::vector<float> make_points(std::size_t point_count)
{
    std::vector<float> points(point_count * dimensions);
    for (std::size_t point = 0; point < point_count; ++point)
    {
        points[point * dimensions] = static_cast<float>((point * 17) % 97) * 0.11f;
        points[point * dimensions + 1] = static_cast<float>((point * 29) % 89) * 0.07f;
        points[point * dimensions + 2] = static_cast<float>((point * 43) % 83) * 0.05f;
    }
    return points;
}

inline void expect_distance_rows_equal(const std::vector<std::vector<float>> &expected,
                                       const std::vector<std::vector<float>> &actual)
{
    ASSERT_EQ(expected.size(), actual.size());
    for (std::size_t row = 0; row < expected.size(); ++row)
    {
        auto expected_row = expected[row];
        auto actual_row = actual[row];
        std::sort(expected_row.begin(), expected_row.end());
        std::sort(actual_row.begin(), actual_row.end());
        ASSERT_EQ(expected_row.size(), actual_row.size()) << "row " << row;
        for (std::size_t column = 0; column < expected_row.size(); ++column)
            EXPECT_NEAR(expected_row[column], actual_row[column], 1.0e-4f)
                << "row " << row << ", column " << column;
    }
}

inline std::vector<std::vector<float>> distance_rows(const std::vector<float> &distances,
                                                     std::size_t query_count,
                                                     std::size_t neighbor_count)
{
    std::vector<std::vector<float>> rows(query_count);
    for (std::size_t row = 0; row < query_count; ++row)
    {
        const auto begin = distances.begin() + row * neighbor_count;
        rows[row] = {begin, begin + neighbor_count};
    }
    return rows;
}
} // namespace flanntest_dp

#endif