/**********************************************************************
 * Copyright (c) 2021 Intel Corporation. All Rights Reserved
 *
 * THE BSD LICENSE
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *************************************************************************/

#ifdef _WIN32
#define ONEDPL_USE_PREDEFINED_POLICIES 0
#endif
#include <oneapi/dpl/algorithm>
#include <oneapi/dpl/execution>
#include <sycl/sycl.hpp>
#include <tbb/tbb.h>

#include "kdtree_dpcpp_3d_index.h"
#include <flann/algorithms/dist.h>
#include "result_set.h"
// #define THRUST_DEBUG 1

#include "heap.h"
#include "kdtree_dpcpp_builder.h"
#include <mutex>
#include <numeric>
#include <time.h>

namespace flann
{
namespace KdTreeDevicePrivate
{
template <typename GPUResultSet, typename Distance>

void searchNeighbors(const device::kd_tree_builder_detail::SplitInfo *splits,
                     const sycl::int2 *children, const int *parent, const sycl::float4 *aabbLow,
                     const sycl::float4 *aabbHigh, const sycl::float4 *elements,
                     const sycl::float4 &q, GPUResultSet &result,
                     const Distance &distance = Distance())
{

    bool backtrack = false;
    int lastNode = -1;
    int current = 0;

    device::kd_tree_builder_detail::SplitInfo split;
    while (true)
    {
        if (current == -1)
            break;
        split = splits[current];
        float diff1 = 0.0f;
        if (split.split_dim == 0)
            diff1 = q.x() - split.split_val;
        else if (split.split_dim == 1)
            diff1 = q.y() - split.split_val;
        else if (split.split_dim == 2)
            diff1 = q.z() - split.split_val;

        const sycl::int2 ch = children[current];
        int leftChild = ch.x();
        int bestChild = leftChild;
        int otherChild = ch.y();
        if (leftChild != -1 && diff1 >= 0.0f)
        {
            bestChild = ch.y();
            otherChild = leftChild;
        }
        if (!backtrack)
        {
            /* If this is a leaf node, then do check and return. */
            if (leftChild == -1)
            {
                for (int i = split.left; i < split.right; ++i)
                {
                    float dist = distance.dist(elements[i], q);
                    result.insert(i, dist);
                    // if (dist==0)printf("dist [%d]%f\n", i, dist);
                }
                backtrack = true;
                lastNode = current;
                current = parent[current];
            }
            else
            { // go to closer child node
                lastNode = current;
                current = bestChild;
            }
        }
#if 1
        else
        { // continue moving back up the tree or visit far node?
            // minimum possible distance between query point and a point inside the AABB
            float mindistsq = 0;
            sycl::float4 aabbMin = aabbLow[otherChild];
            sycl::float4 aabbMax = aabbHigh[otherChild];

            if (q.x() < aabbMin.x())
                mindistsq += distance.axisDist(q.x(), aabbMin.x());
            else if (q.x() > aabbMax.x())
                mindistsq += distance.axisDist(q.x(), aabbMax.x());
            if (q.y() < aabbMin.y())
                mindistsq += distance.axisDist(q.y(), aabbMin.y());
            else if (q.y() > aabbMax.y())
                mindistsq += distance.axisDist(q.y(), aabbMax.y());
            if (q.z() < aabbMin.z())
                mindistsq += distance.axisDist(q.z(), aabbMin.z());
            else if (q.z() > aabbMax.z())
                mindistsq += distance.axisDist(q.z(), aabbMax.z());
            //  the far node was NOT the last node (== not visited yet) AND there could be a closer
            //  point in it
            if ((lastNode == bestChild) && (mindistsq <= result.worstDist()))
            {
                lastNode = current;
                current = otherChild;
                backtrack = false;
            }
            else
            {
                lastNode = current;
                current = parent[current];
            }
        }
#endif
    }
}

template <typename GPUResultSet, typename Distance>

void nearestKernel(const device::kd_tree_builder_detail::SplitInfo *splits,
                   const sycl::int2 *children, const int *parent, const sycl::float4 *aabbMin,
                   const sycl::float4 *aabbMax, const sycl::float4 *elements, const float *query,
                   int stride, int resultStride, int *resultIndex, float *resultDist, int querysize,
                   GPUResultSet result, sycl::nd_item<3> item_ct1, Distance dist = Distance(),
                   const int *vind = nullptr, int *invalid_flag = nullptr, int remap_count = 0)
{
    size_t tid =
        item_ct1.get_local_range().get(2) * item_ct1.get_group(2) + item_ct1.get_local_id(2);

    if (tid >= querysize)
        return;

    sycl::float4 q =
        sycl::float4(query[tid * stride], query[tid * stride + 1], query[tid * stride + 2], 0);
    if (!(sycl::isfinite(q.x()) && sycl::isfinite(q.y()) && sycl::isfinite(q.z())))
    {
        if (invalid_flag != nullptr)
        {
            sycl::atomic_ref<int, sycl::memory_order::relaxed, sycl::memory_scope::system,
                             sycl::access::address_space::global_space>(*invalid_flag)
                .fetch_or(1);
        }
        else if (remap_count > 0)
        {
            int *out_idx = resultIndex + tid * resultStride;
            float *out_dist = resultDist != nullptr ? resultDist + tid * resultStride : nullptr;
            for (int i = 0; i < remap_count; ++i)
            {
                out_idx[i] = -1;
                if (out_dist != nullptr)
                    out_dist[i] = std::numeric_limits<float>::quiet_NaN();
            }
        }
        return;
    }
    result.setResultLocation(resultDist, resultIndex, tid, resultStride);
    searchNeighbors(splits, children, parent, aabbMin, aabbMax, elements, q, result, dist);
    result.finish();
    if (vind != nullptr && remap_count > 0)
    {
        int *out = resultIndex + tid * resultStride;
        for (int i = 0; i < remap_count; ++i)
        {
            if (out[i] >= 0)
                out[i] = vind[out[i]];
        }
    }
}

} // namespace KdTreeDevicePrivate

namespace
{
inline sycl::queue select_or_fallback_queue(const std::string &device,
                                            const sycl::queue *supplied_queue)
{
    if (supplied_queue)
        return *supplied_queue;
    if (device == "CPU")
        return sycl::queue(sycl::cpu_selector_v);
    try
    {
        return sycl::queue(sycl::gpu_selector_v);
    }
    catch (const sycl::exception &)
    {
        return sycl::queue(sycl::default_selector_v);
    }
}
} // namespace

//! contains some pointers that use device types and that cannot be easily
//! forward-declared.
//! basically it contains all GPU buffers
template <typename Distance> struct KDTreeDpcpp3dIndex<Distance>::GpuHelper
{
    DeviceArray<device::kd_tree_builder_detail::SplitInfo> *gpu_splits_;
    DeviceArray<int> *gpu_parent_;
    DeviceArray<sycl::int2> *gpu_child1_;
    DeviceArray<sycl::float4> *gpu_aabb_min_;
    DeviceArray<sycl::float4> *gpu_aabb_max_;
    DeviceArray<sycl::float4> *gpu_points_;
    DeviceArray<int> *gpu_vind_;
    DeviceArray<int> *gpu_invalid_flag_;
    mutable std::mutex flag_mutex_;
    sycl::queue queue;

    GpuHelper(const std::string &device, const sycl::queue *supplied_queue)
        : gpu_splits_(0), gpu_parent_(0), gpu_child1_(0), gpu_aabb_min_(0), gpu_aabb_max_(0),
          gpu_points_(0), gpu_vind_(0), gpu_invalid_flag_(0),
          queue(select_or_fallback_queue(device, supplied_queue))
    {
        gpu_invalid_flag_ = new DeviceArray<int>();
        gpu_invalid_flag_->create(1, HOST_MEMORY, &queue);
    }

    ~GpuHelper()
    {
        delete gpu_splits_;
        gpu_splits_ = 0;
        delete gpu_parent_;
        gpu_parent_ = 0;
        delete gpu_child1_;
        gpu_child1_ = 0;
        delete gpu_aabb_max_;
        gpu_aabb_max_ = 0;
        delete gpu_aabb_min_;
        gpu_aabb_min_ = 0;
        delete gpu_vind_;
        gpu_vind_ = 0;
        delete gpu_invalid_flag_;
        gpu_invalid_flag_ = 0;

        delete gpu_points_;
        gpu_points_ = 0;
    }
};

//! thrust transform functor
//! transforms indices in the internal data set back to the original indices
struct map_indices
{
    const int *v_;

    map_indices(const int *v) : v_(v) {}

    float operator()(const int &i) const
    {
        if (i >= 0)
            return v_[i];
        else
            return i;
    }
};

//! implementation of L2 distance for the SYCL kernels
struct DeviceL2
{

    static float

    axisDist(float a, float b)
    {
        return (a - b) * (a - b);
    }

    static float

    dist(sycl::float4 a, sycl::float4 b)
    {
        sycl::float4 diff = a - b;
        // if (dot(diff, diff)==0)printf("a %f %f %f, b %f %f %f\n", a.x(), a.y(), a.z(), b.x(),
        // b.y(), b.z());
        return sycl::dot(diff, diff);
    }
};

//! implementation of L1 distance for the SYCL kernels
//! NOT TESTED!
struct DeviceL1
{

    static float

    axisDist(float a, float b)
    {
        return sycl::fabs(a - b);
    }

    static float

    dist(sycl::float4 a, sycl::float4 b)
    {
        return sycl::fabs(a.x() - b.x()) + sycl::fabs(a.y() - b.y()) + sycl::fabs(a.z() - b.z()) +
               sycl::fabs(a.w() - b.w());
    }
};

//! used to adapt CPU and GPU distance types.
//! specializations define the ::type as their corresponding GPU distance type
//! \see GpuDistance< L2<float> >, GpuDistance< L2_Simple<float> >
template <class Distance> struct GpuDistance
{
};

template <> struct GpuDistance<L2<float>>
{
    typedef DeviceL2 type;
};

template <> struct GpuDistance<L2_Simple<float>>
{
    typedef DeviceL2 type;
};
template <> struct GpuDistance<L1<float>>
{
    typedef DeviceL1 type;
};

template <typename Distance>
void KDTreeDpcpp3dIndex<Distance>::validateFiniteMatrix(const Matrix<ElementType> &matrix,
                                                        const char *name) const
{
    if (matrix.rows == 0 || matrix.cols == 0)
        return;

    sycl::queue queue = gpu_helper_->queue;
    int *invalid = sycl::malloc_device<int>(1, queue);
    if (!invalid)
        throw std::bad_alloc();
    int host_invalid = 0;

    const size_t value_count = matrix.rows * matrix.cols;
    const size_t stride = matrix.stride / sizeof(ElementType);
    const size_t column_count = matrix.cols;
    const ElementType *values = matrix.ptr();
    const ElementType max_finite_value = std::numeric_limits<ElementType>::max();
    try
    {
        queue.fill(invalid, 0, 1).wait_and_throw();
        queue
            .parallel_for(sycl::range<1>(value_count),
                          [=](sycl::id<1> index)
                          {
                              const size_t row = index[0] / column_count;
                              const size_t column = index[0] % column_count;
                              const ElementType value = values[row * stride + column];
                              if (!(value >= -max_finite_value && value <= max_finite_value))
                              {
                                  sycl::atomic_ref<int, sycl::memory_order::relaxed,
                                                   sycl::memory_scope::device,
                                                   sycl::access::address_space::global_space>
                                      invalid_flag(*invalid);
                                  invalid_flag.fetch_or(1);
                              }
                          })
            .wait_and_throw();
        queue.memcpy(&host_invalid, invalid, sizeof(host_invalid)).wait_and_throw();
    }
    catch (...)
    {
        sycl::free(invalid, queue);
        throw;
    }

    sycl::free(invalid, queue);
    if (host_invalid != 0)
        throw FLANNException(std::string("KD-tree oneAPI ") + name + " values must be finite");
}

template <typename Distance>
sycl::event KDTreeDpcpp3dIndex<Distance>::launchKnnKernel(
    const ElementType *q_ptr, int *idx_ptr, DistanceType *dist_ptr, size_t query_rows, int istride,
    int ostride, size_t knn, const SearchParams &params, int *invalid_flag_ptr,
    const std::vector<sycl::event> &deps) const
{
    sycl::queue q_ct1 = gpu_helper_->queue;
    const int threadsPerBlock = q_ct1.get_device().is_cpu() ? 1 : 96;
    const int blocksPerGrid = (query_rows + threadsPerBlock - 1) / threadsPerBlock;

    const float epsError = 1 + params.eps;
    const bool sorted = true; // params.sorted;
    const bool use_heap = params.use_heap;
    typename GpuDistance<Distance>::type distance;
    const int knn_int = static_cast<int>(knn);

    auto gpu_splits_ptr = gpu_helper_->gpu_splits_->ptr();
    auto gpu_child1_ptr = gpu_helper_->gpu_child1_->ptr();
    auto gpu_parent_ptr = gpu_helper_->gpu_parent_->ptr();
    auto gpu_aabb_min_ptr = gpu_helper_->gpu_aabb_min_->ptr();
    auto gpu_aabb_max_ptr = gpu_helper_->gpu_aabb_max_->ptr();
    auto gpu_points_ptr = gpu_helper_->gpu_points_->ptr();
    auto gpu_vind_ptr = gpu_helper_->gpu_vind_->ptr();

    return q_ct1.submit(
        [&](sycl::handler &cgh)
        {
            if (!deps.empty())
                cgh.depends_on(deps);
            const sycl::nd_range<3> range(sycl::range<3>(1, 1, blocksPerGrid) *
                                              sycl::range<3>(1, 1, threadsPerBlock),
                                          sycl::range<3>(1, 1, threadsPerBlock));
            if (knn == 1)
            {
                cgh.parallel_for(range,
                                 [=](sycl::nd_item<3> item_ct1)
                                 {
                                     KdTreeDevicePrivate::nearestKernel(
                                         gpu_splits_ptr, gpu_child1_ptr, gpu_parent_ptr,
                                         gpu_aabb_min_ptr, gpu_aabb_max_ptr, gpu_points_ptr, q_ptr,
                                         istride, ostride, idx_ptr, dist_ptr, query_rows,
                                         flann::device::SingleResultSet<float>(epsError), item_ct1,
                                         distance, gpu_vind_ptr, invalid_flag_ptr, 1);
                                 });
            }
            else if (use_heap)
            {
                cgh.parallel_for(
                    range,
                    [=](sycl::nd_item<3> item_ct1)
                    {
                        KdTreeDevicePrivate::nearestKernel(
                            gpu_splits_ptr, gpu_child1_ptr, gpu_parent_ptr, gpu_aabb_min_ptr,
                            gpu_aabb_max_ptr, gpu_points_ptr, q_ptr, istride, ostride, idx_ptr,
                            dist_ptr, query_rows,
                            flann::device::KnnResultSet<float, true>(knn, sorted, epsError),
                            item_ct1, distance, gpu_vind_ptr, invalid_flag_ptr, knn_int);
                    });
            }
            else
            {
                cgh.parallel_for(
                    range,
                    [=](sycl::nd_item<3> item_ct1)
                    {
                        KdTreeDevicePrivate::nearestKernel(
                            gpu_splits_ptr, gpu_child1_ptr, gpu_parent_ptr, gpu_aabb_min_ptr,
                            gpu_aabb_max_ptr, gpu_points_ptr, q_ptr, istride, ostride, idx_ptr,
                            dist_ptr, query_rows,
                            flann::device::KnnResultSet<float, false>(knn, sorted, epsError),
                            item_ct1, distance, gpu_vind_ptr, invalid_flag_ptr, knn_int);
                    });
            }
        });
}

template <typename Distance>
sycl::event KDTreeDpcpp3dIndex<Distance>::knnSearchGpuAsync(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<DistanceType> &dists,
    size_t knn, const SearchParams &params, const std::vector<sycl::event> &deps) const
{
    if (!params.matrices_in_gpu_ram)
        throw FLANNException("knnSearchGpuAsync requires params.matrices_in_gpu_ram == true");
    if (knn == 0 || knn > size_)
        throw FLANNException("kNN search requires k between 1 and the dataset size");
    if (queries.rows == 0)
    {
        if (deps.empty())
            return sycl::event{};
        if (deps.size() == 1)
            return deps.front();
        return gpu_helper_->queue.ext_oneapi_submit_barrier(deps);
    }

    assert(indices.rows >= queries.rows);
    assert(dists.rows >= queries.rows);
    assert(int(indices.cols) >= knn);
    assert(dists.cols == indices.cols && dists.stride == indices.stride);
    const int istride = queries.stride / sizeof(ElementType);
    const int ostride = indices.stride / sizeof(int);

    return launchKnnKernel(queries.ptr(), indices.ptr(), dists.ptr(), queries.rows, istride,
                           ostride, knn, params, nullptr, deps);
}

template <typename Distance>
int KDTreeDpcpp3dIndex<Distance>::knnSearchGpu(const Matrix<ElementType> &queries,
                                               Matrix<int> &indices, Matrix<DistanceType> &dists,
                                               size_t knn, const SearchParams &params) const
{
    if (knn == 0 || knn > size_)
        throw FLANNException("kNN search requires k between 1 and the dataset size");
    if (!params.matrices_in_gpu_ram)
        validateFiniteHostMatrix(queries, "query");
    if (queries.rows == 0)
        return 0;

    sycl::queue q_ct1 = gpu_helper_->queue;
    assert(indices.rows >= queries.rows);
    assert(dists.rows >= queries.rows);
    assert(int(indices.cols) >= knn);
    assert(dists.cols == indices.cols && dists.stride == indices.stride);
    const int istride = queries.stride / sizeof(ElementType);
    const int ostride = indices.stride / sizeof(int);
    const bool matrices_on_gpu = params.matrices_in_gpu_ram;

    if (!matrices_on_gpu)
    {
        DeviceArray<ElementType> queriesDev;
        queriesDev.create(istride * queries.rows, DEVICE_MEMORY, &q_ct1);
        DeviceArray<ElementType> distsDev;
        distsDev.create(queries.rows * ostride, DEVICE_MEMORY, &q_ct1);
        DeviceArray<int> indicesDev;
        indicesDev.create(queries.rows * ostride, DEVICE_MEMORY, &q_ct1);

        sycl::event copy_q_ev =
            q_ct1.memcpy(queriesDev.ptr(), queries.ptr(), queries.stride * queries.rows);
        sycl::event search_ev =
            launchKnnKernel(queriesDev.ptr(), indicesDev.ptr(), distsDev.ptr(), queries.rows,
                            istride, ostride, knn, params, nullptr, {copy_q_ev});

        sycl::event copy_dists_ev =
            q_ct1.memcpy(dists.ptr(), distsDev.ptr(), dists.stride * dists.rows, search_ev);
        sycl::event copy_indices_ev =
            q_ct1.memcpy(indices.ptr(), indicesDev.ptr(), indices.stride * indices.rows, search_ev);
        copy_dists_ev.wait_and_throw();
        copy_indices_ev.wait_and_throw();

        if (knn == 1)
        {
            float s = 0;
            for (size_t row = 0; row < queries.rows; ++row)
            {
                const float d = dists[row][0];
                s += (d <= 100) ? (d / 100) : 1.0f;
            }
            return s;
        }
    }
    else
    {
        std::lock_guard<std::mutex> lock(gpu_helper_->flag_mutex_);
        int *invalid_flag_ptr = gpu_helper_->gpu_invalid_flag_->ptr();
        *invalid_flag_ptr = 0;
        launchKnnKernel(queries.ptr(), indices.ptr(), dists.ptr(), queries.rows, istride, ostride,
                        knn, params, invalid_flag_ptr, {})
            .wait_and_throw();
        if (*invalid_flag_ptr != 0)
            throw FLANNException("KD-tree oneAPI query values must be finite");
    }
    return 0;
}

template <typename Distance>
int KDTreeDpcpp3dIndex<Distance>::radiusSearchGpu(const Matrix<ElementType> &queries,
                                                  std::vector<std::vector<int>> &indices,
                                                  std::vector<std::vector<DistanceType>> &dists,
                                                  float radius, const SearchParams &params) const
{
    validateFiniteHostMatrix(queries, "query");
    validateRadius(radius);
    if (queries.rows == 0)
    {
        indices.clear();
        dists.clear();
        return 0;
    }

    sycl::queue q_ct1 = gpu_helper_->queue;
    const int threadsPerBlock = q_ct1.get_device().is_cpu() ? 1 : 96;
    int max_neighbors = params.max_neighbors;
    bool sorted = params.sorted;
    bool use_heap = FLANN_False;
    if (indices.size() < queries.rows)
        indices.resize(queries.rows);
    if (dists.size() < queries.rows)
        dists.resize(queries.rows);

    int istride = queries.stride / sizeof(ElementType);

    DeviceArray<float> queriesDev(istride * queries.rows, &q_ct1);
    std::copy( // oneapi::dpl::execution::make_device_policy(q_ct1),
        queries.ptr(), queries.ptr() + istride * queries.rows, queriesDev.begin());
    DeviceArray<int> countsDev(queries.rows, &q_ct1, 0);
    DeviceArray<int> tmpDev(queries.rows, &q_ct1);

    typename GpuDistance<Distance>::type distance;

    int blocksPerGrid = (queries.rows + threadsPerBlock - 1) / threadsPerBlock;

    q_ct1
        .submit(
            [&](sycl::handler &cgh)
            {
                auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                auto queriesDev_ct6 = queriesDev.ptr();
                auto countsDev_ct9 = countsDev.ptr();

                cgh.parallel_for(
                    sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                          sycl::range<3>(1, 1, threadsPerBlock),
                                      sycl::range<3>(1, 1, threadsPerBlock)),
                    [=](sycl::nd_item<3> item_ct1)
                    {
                        KdTreeDevicePrivate::nearestKernel(
                            gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2, gpu_aabb_min_ct3,
                            gpu_aabb_max_ct4, gpu_points_ct5, queriesDev_ct6, istride, 1,
                            countsDev_ct9, 0, queries.rows,
                            flann::device::CountingRadiusResultSet<float>(radius, max_neighbors),
                            item_ct1, distance);
                    });
            })
        .wait();

    int neighbors_last_elem = countsDev.back();
    std::exclusive_scan( // oneapi::dpl::execution::make_device_policy(q_ct1),
        countsDev.begin(), countsDev.end(), countsDev.begin(), 0);
    size_t total_neighbors = neighbors_last_elem + countsDev.back();

    if (max_neighbors == 0)
        return total_neighbors;

    DeviceArray<int> indicesDev(total_neighbors, &q_ct1, -1);
    DeviceArray<float> distsDev(total_neighbors, &q_ct1, -1);

    if (max_neighbors < 0)
    {
        q_ct1
            .submit(
                [&](sycl::handler &cgh)
                {
                    auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                    auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                    auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                    auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                    auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                    auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                    auto queriesDev_ct6 = queriesDev.ptr();
                    auto indicesDev_ct9 = indicesDev.ptr();
                    auto distsDev_ct10 = distsDev.ptr();
                    auto countsDev_ct9 = countsDev.ptr();

                    cgh.parallel_for(sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                                           sycl::range<3>(1, 1, threadsPerBlock),
                                                       sycl::range<3>(1, 1, threadsPerBlock)),
                                     [=](sycl::nd_item<3> item_ct1)
                                     {
                                         KdTreeDevicePrivate::nearestKernel(
                                             gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2,
                                             gpu_aabb_min_ct3, gpu_aabb_max_ct4, gpu_points_ct5,
                                             queriesDev_ct6, istride, 1, indicesDev_ct9,
                                             distsDev_ct10, queries.rows,
                                             flann::device::RadiusResultSet<float>(
                                                 radius, countsDev_ct9, sorted),
                                             item_ct1, distance);
                                     });
                })
            .wait();
    }
    else
    {
        if (use_heap)
        {
            q_ct1
                .submit(
                    [&](sycl::handler &cgh)
                    {
                        auto gpu_splits__ct0 = gpu_helper_->gpu_splits_->ptr();
                        auto gpu_child1__ct1 = gpu_helper_->gpu_child1_->ptr();
                        auto gpu_parent__ct2 = gpu_helper_->gpu_parent_->ptr();
                        auto gpu_aabb_min__ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                        auto gpu_aabb_max__ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                        auto gpu_points__ct5 = gpu_helper_->gpu_points_->ptr();
                        auto queriesDev_ct6 = queriesDev.ptr();
                        auto indicesDev_ct9 = indicesDev.ptr();
                        auto distsDev_ct10 = distsDev.ptr();
                        auto countsDev_ct9 = countsDev.ptr();

                        cgh.parallel_for(
                            sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                                  sycl::range<3>(1, 1, threadsPerBlock),
                                              sycl::range<3>(1, 1, threadsPerBlock)),
                            [=](sycl::nd_item<3> item_ct1)
                            {
                                KdTreeDevicePrivate::nearestKernel(
                                    gpu_splits__ct0, gpu_child1__ct1, gpu_parent__ct2,
                                    gpu_aabb_min__ct3, gpu_aabb_max__ct4, gpu_points__ct5,
                                    queriesDev_ct6, istride, 1, indicesDev_ct9, distsDev_ct10,
                                    queries.rows,
                                    flann::device::RadiusKnnResultSet<float, true>(
                                        radius, max_neighbors, countsDev_ct9, sorted),
                                    item_ct1, distance);
                            });
                    })
                .wait();
        }
        else
        {
            q_ct1
                .submit(
                    [&](sycl::handler &cgh)
                    {
                        auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                        auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                        auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                        auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                        auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                        auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                        auto queriesDev_ct6 = queriesDev.ptr();
                        auto indicesDev_ct9 = indicesDev.ptr();
                        auto distsDev_ct10 = distsDev.ptr();
                        auto countsDev_ct9 = countsDev.ptr();

                        cgh.parallel_for(
                            sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                                  sycl::range<3>(1, 1, threadsPerBlock),
                                              sycl::range<3>(1, 1, threadsPerBlock)),
                            [=](sycl::nd_item<3> item_ct1)
                            {
                                KdTreeDevicePrivate::nearestKernel(
                                    gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2,
                                    gpu_aabb_min_ct3, gpu_aabb_max_ct4, gpu_points_ct5,
                                    queriesDev_ct6, istride, 1, indicesDev_ct9, distsDev_ct10,
                                    queries.rows,
                                    flann::device::RadiusKnnResultSet<float, false>(
                                        radius, max_neighbors, countsDev_ct9, sorted),
                                    item_ct1, distance);
                            });
                    })
                .wait();
        }
    }

    if (indicesDev.size() > 0)
    {
        q_ct1
            .submit(
                [&](sycl::handler &cgh)
                {
                    par_indices(indicesDev.ptr(), gpu_helper_->gpu_vind_->ptr(), indicesDev.size(),
                                cgh);
                })
            .wait_and_throw();
    }

    tbb::parallel_for(tbb::blocked_range<size_t>(0, queries.rows),
                      [&](const tbb::blocked_range<size_t> &range)
                      {
                          for (size_t i = range.begin(); i < range.end(); ++i)
                          {
                              int counts;
                              if (i < queries.rows - 1)
                                  counts = countsDev[i + 1] - countsDev[i];
                              else
                                  counts = neighbors_last_elem;

                              dists[i].assign(distsDev.begin() + countsDev[i],
                                              distsDev.begin() + countsDev[i] + counts);
                              indices[i].assign(indicesDev.begin() + countsDev[i],
                                                indicesDev.begin() + countsDev[i] + counts);
                          }
                      });

    return total_neighbors;
}

template <typename Distance>
int KDTreeDpcpp3dIndex<Distance>::radiusSearchGpu(const Matrix<ElementType> &queries,
                                                  std::vector<int> &indices,
                                                  std::vector<DistanceType> &dists,
                                                  std::vector<int> &row_splits, float radius,
                                                  const SearchParams &params) const
{
    validateFiniteHostMatrix(queries, "query");
    validateRadius(radius);
    if (queries.rows == 0)
    {
        indices.clear();
        dists.clear();
        row_splits.clear();
        return 0;
    }

    sycl::queue q_ct1 = gpu_helper_->queue;
    const int threadsPerBlock = q_ct1.get_device().is_cpu() ? 1 : 96;
    int max_neighbors = params.max_neighbors;
    bool sorted = params.sorted;
    bool use_heap = FLANN_False;
    if (indices.size() < queries.rows)
        indices.resize(queries.rows);
    if (dists.size() < queries.rows)
        dists.resize(queries.rows);

    int istride = queries.stride / sizeof(ElementType);

    DeviceArray<float> queriesDev(istride * queries.rows, &q_ct1);
    std::copy( // oneapi::dpl::execution::make_device_policy(q_ct1),
        queries.ptr(), queries.ptr() + istride * queries.rows, queriesDev.begin());
    DeviceArray<int> countsDev(queries.rows, &q_ct1, 0);

    typename GpuDistance<Distance>::type distance;

    int blocksPerGrid = (queries.rows + threadsPerBlock - 1) / threadsPerBlock;

    q_ct1
        .submit(
            [&](sycl::handler &cgh)
            {
                auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                auto queriesDev_ct6 = queriesDev.ptr();
                auto countsDev_ct9 = countsDev.ptr();

                cgh.parallel_for(
                    sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                          sycl::range<3>(1, 1, threadsPerBlock),
                                      sycl::range<3>(1, 1, threadsPerBlock)),
                    [=](sycl::nd_item<3> item_ct1)
                    {
                        KdTreeDevicePrivate::nearestKernel(
                            gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2, gpu_aabb_min_ct3,
                            gpu_aabb_max_ct4, gpu_points_ct5, queriesDev_ct6, istride, 1,
                            countsDev_ct9, 0, queries.rows,
                            flann::device::CountingRadiusResultSet<float>(radius, max_neighbors),
                            item_ct1, distance);
                    });
            })
        .wait();

    int neighbors_last_elem = countsDev.back();
    std::exclusive_scan( // oneapi::dpl::execution::make_device_policy(q_ct1),
        countsDev.begin(), countsDev.end(), countsDev.begin(), 0);
    size_t total_neighbors = neighbors_last_elem + countsDev.back();
    if (max_neighbors == 0)
        return total_neighbors;

    DeviceArray<int> indicesDev(total_neighbors, &q_ct1);
    std::fill( // oneapi::dpl::execution::make_device_policy(q_ct1),
        indicesDev.begin(), indicesDev.end(), -1);

    DeviceArray<float> distsDev(total_neighbors, &q_ct1);
    std::fill( // oneapi::dpl::execution::make_device_policy(q_ct1),
        distsDev.begin(), distsDev.end(), -1 /*std::numeric_limits<float>::infinity()*/);

    if (max_neighbors < 0)
    {
        q_ct1
            .submit(
                [&](sycl::handler &cgh)
                {
                    auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                    auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                    auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                    auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                    auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                    auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                    auto queriesDev_ct6 = queriesDev.ptr();
                    auto indicesDev_ct9 = indicesDev.ptr();
                    auto distsDev_ct10 = distsDev.ptr();
                    auto countsDev_ct9 = countsDev.ptr();

                    cgh.parallel_for(sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                                           sycl::range<3>(1, 1, threadsPerBlock),
                                                       sycl::range<3>(1, 1, threadsPerBlock)),
                                     [=](sycl::nd_item<3> item_ct1)
                                     {
                                         KdTreeDevicePrivate::nearestKernel(
                                             gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2,
                                             gpu_aabb_min_ct3, gpu_aabb_max_ct4, gpu_points_ct5,
                                             queriesDev_ct6, istride, 1, indicesDev_ct9,
                                             distsDev_ct10, queries.rows,
                                             flann::device::RadiusResultSet<float>(
                                                 radius, countsDev_ct9, sorted),
                                             item_ct1, distance);
                                     });
                })
            .wait();
    }
    else
    {
        if (use_heap)
        {
            q_ct1
                .submit(
                    [&](sycl::handler &cgh)
                    {
                        auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                        auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                        auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                        auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                        auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                        auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                        auto queriesDev_ct6 = queriesDev.ptr();
                        auto indicesDev_ct9 = indicesDev.ptr();
                        auto distsDev_ct10 = distsDev.ptr();
                        auto countsDev_ct9 = countsDev.ptr();

                        cgh.parallel_for(
                            sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                                  sycl::range<3>(1, 1, threadsPerBlock),
                                              sycl::range<3>(1, 1, threadsPerBlock)),
                            [=](sycl::nd_item<3> item_ct1)
                            {
                                KdTreeDevicePrivate::nearestKernel(
                                    gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2,
                                    gpu_aabb_min_ct3, gpu_aabb_max_ct4, gpu_points_ct5,
                                    queriesDev_ct6, istride, 1, indicesDev_ct9, distsDev_ct10,
                                    queries.rows,
                                    flann::device::RadiusKnnResultSet<float, true>(
                                        radius, max_neighbors, countsDev_ct9, sorted),
                                    item_ct1, distance);
                            });
                    })
                .wait();
        }
        else
        {
            q_ct1
                .submit(
                    [&](sycl::handler &cgh)
                    {
                        auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                        auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                        auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                        auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                        auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                        auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                        auto queriesDev_ct6 = queriesDev.ptr();
                        auto indicesDev_ct9 = indicesDev.ptr();
                        auto distsDev_ct10 = distsDev.ptr();
                        auto countsDev_ct9 = countsDev.ptr();

                        cgh.parallel_for(
                            sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                                  sycl::range<3>(1, 1, threadsPerBlock),
                                              sycl::range<3>(1, 1, threadsPerBlock)),
                            [=](sycl::nd_item<3> item_ct1)
                            {
                                KdTreeDevicePrivate::nearestKernel(
                                    gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2,
                                    gpu_aabb_min_ct3, gpu_aabb_max_ct4, gpu_points_ct5,
                                    queriesDev_ct6, istride, 1, indicesDev_ct9, distsDev_ct10,
                                    queries.rows,
                                    flann::device::RadiusKnnResultSet<float, false>(
                                        radius, max_neighbors, countsDev_ct9, sorted),
                                    item_ct1, distance);
                            });
                    })
                .wait();
        }
    }

    if (indicesDev.size() > 0)
    {
        q_ct1
            .submit(
                [&](sycl::handler &cgh)
                {
                    par_indices(indicesDev.ptr(), gpu_helper_->gpu_vind_->ptr(), indicesDev.size(),
                                cgh);
                })
            .wait_and_throw();
    }

    indices.assign(indicesDev.begin(), indicesDev.end());
    dists.assign(distsDev.begin(), distsDev.end());
    row_splits.assign(countsDev.begin(), countsDev.end());

    return total_neighbors;
};

template <typename Distance>
int KDTreeDpcpp3dIndex<Distance>::radiusSearchGpu(const Matrix<ElementType> &queries,
                                                  Matrix<int> &indices, Matrix<DistanceType> &dists,
                                                  Matrix<int> &row_splits, float radius,
                                                  const SearchParams &params) const
{
    validateFiniteHostMatrix(queries, "query");
    validateRadius(radius);
    if (queries.rows == 0)
        return 0;

    sycl::queue q_ct1 = gpu_helper_->queue;
    const int threadsPerBlock = q_ct1.get_device().is_cpu() ? 1 : 96;
    int max_neighbors = params.max_neighbors;
    bool sorted = params.sorted;
    bool use_heap = FLANN_False;

    int istride = queries.stride / sizeof(ElementType);

    DeviceArray<float> queriesDev(istride * queries.rows, &q_ct1);
    std::copy( // oneapi::dpl::execution::make_device_policy(q_ct1),
        queries.ptr(), queries.ptr() + istride * queries.rows, queriesDev.begin());
    DeviceArray<int> countsDev(queries.rows, &q_ct1, 0);

    typename GpuDistance<Distance>::type distance;

    int blocksPerGrid = (queries.rows + threadsPerBlock - 1) / threadsPerBlock;

    q_ct1
        .submit(
            [&](sycl::handler &cgh)
            {
                auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                auto queriesDev_ct6 = queriesDev.ptr();
                auto countsDev_ct9 = countsDev.ptr();

                cgh.parallel_for(
                    sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                          sycl::range<3>(1, 1, threadsPerBlock),
                                      sycl::range<3>(1, 1, threadsPerBlock)),
                    [=](sycl::nd_item<3> item_ct1)
                    {
                        KdTreeDevicePrivate::nearestKernel(
                            gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2, gpu_aabb_min_ct3,
                            gpu_aabb_max_ct4, gpu_points_ct5, queriesDev_ct6, istride, 1,
                            countsDev_ct9, 0, queries.rows,
                            flann::device::CountingRadiusResultSet<float>(radius, max_neighbors),
                            item_ct1, distance);
                    });
            })
        .wait();

    int neighbors_last_elem = countsDev.back();
    std::exclusive_scan( // oneapi::dpl::execution::make_device_policy(q_ct1),
        countsDev.begin(), countsDev.end(), countsDev.begin(), 0);
    size_t total_neighbors = neighbors_last_elem + countsDev.back();
    if (max_neighbors == 0)
        return total_neighbors;

    if (indices.rows * indices.cols < total_neighbors ||
        dists.rows * dists.cols < total_neighbors ||
        row_splits.rows * row_splits.cols < countsDev.size() + 1)
    {
        throw FLANNException("Insufficient output capacity for split-matrix radius search");
    }

    DeviceArray<int> indicesStorage(total_neighbors, &q_ct1, -1);
    DeviceArray<float> distsStorage(total_neighbors, &q_ct1, -1.0f);
    int *indicesDev = indicesStorage.ptr();
    float *distsDev = distsStorage.ptr();
    q_ct1.fill(indicesDev, -1, total_neighbors).wait_and_throw();
    q_ct1.fill(distsDev, -1.0f, total_neighbors).wait_and_throw();

    if (max_neighbors < 0)
    {
        q_ct1
            .submit(
                [&](sycl::handler &cgh)
                {
                    auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                    auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                    auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                    auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                    auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                    auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                    auto queriesDev_ct6 = queriesDev.ptr();
                    auto indicesDev_ct9 = indicesDev;
                    auto distsDev_ct10 = distsDev;
                    auto countsDev_ct9 = countsDev.ptr();

                    cgh.parallel_for(sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                                           sycl::range<3>(1, 1, threadsPerBlock),
                                                       sycl::range<3>(1, 1, threadsPerBlock)),
                                     [=](sycl::nd_item<3> item_ct1)
                                     {
                                         KdTreeDevicePrivate::nearestKernel(
                                             gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2,
                                             gpu_aabb_min_ct3, gpu_aabb_max_ct4, gpu_points_ct5,
                                             queriesDev_ct6, istride, 1, indicesDev_ct9,
                                             distsDev_ct10, queries.rows,
                                             flann::device::RadiusResultSet<float>(
                                                 radius, countsDev_ct9, sorted),
                                             item_ct1, distance);
                                     });
                })
            .wait();
    }
    else
    {
        if (use_heap)
        {
            q_ct1
                .submit(
                    [&](sycl::handler &cgh)
                    {
                        auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                        auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                        auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                        auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                        auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                        auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                        auto queriesDev_ct6 = queriesDev.ptr();
                        auto indicesDev_ct9 = indicesDev;
                        auto distsDev_ct10 = distsDev;
                        auto countsDev_ct9 = countsDev.ptr();

                        cgh.parallel_for(
                            sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                                  sycl::range<3>(1, 1, threadsPerBlock),
                                              sycl::range<3>(1, 1, threadsPerBlock)),
                            [=](sycl::nd_item<3> item_ct1)
                            {
                                KdTreeDevicePrivate::nearestKernel(
                                    gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2,
                                    gpu_aabb_min_ct3, gpu_aabb_max_ct4, gpu_points_ct5,
                                    queriesDev_ct6, istride, 1, indicesDev_ct9, distsDev_ct10,
                                    queries.rows,
                                    flann::device::RadiusKnnResultSet<float, true>(
                                        radius, max_neighbors, countsDev_ct9, sorted),
                                    item_ct1, distance);
                            });
                    })
                .wait();
        }
        else
        {
            q_ct1
                .submit(
                    [&](sycl::handler &cgh)
                    {
                        auto gpu_splits_ct0 = gpu_helper_->gpu_splits_->ptr();
                        auto gpu_child1_ct1 = gpu_helper_->gpu_child1_->ptr();
                        auto gpu_parent_ct2 = gpu_helper_->gpu_parent_->ptr();
                        auto gpu_aabb_min_ct3 = gpu_helper_->gpu_aabb_min_->ptr();
                        auto gpu_aabb_max_ct4 = gpu_helper_->gpu_aabb_max_->ptr();
                        auto gpu_points_ct5 = gpu_helper_->gpu_points_->ptr();
                        auto queriesDev_ct6 = queriesDev.ptr();
                        auto indicesDev_ct9 = indicesDev;
                        auto distsDev_ct10 = distsDev;
                        auto countsDev_ct9 = countsDev.ptr();

                        cgh.parallel_for(
                            sycl::nd_range<3>(sycl::range<3>(1, 1, blocksPerGrid) *
                                                  sycl::range<3>(1, 1, threadsPerBlock),
                                              sycl::range<3>(1, 1, threadsPerBlock)),
                            [=](sycl::nd_item<3> item_ct1)
                            {
                                KdTreeDevicePrivate::nearestKernel(
                                    gpu_splits_ct0, gpu_child1_ct1, gpu_parent_ct2,
                                    gpu_aabb_min_ct3, gpu_aabb_max_ct4, gpu_points_ct5,
                                    queriesDev_ct6, istride, 1, indicesDev_ct9, distsDev_ct10,
                                    queries.rows,
                                    flann::device::RadiusKnnResultSet<float, false>(
                                        radius, max_neighbors, countsDev_ct9, sorted),
                                    item_ct1, distance);
                            });
                    })
                .wait();
        }
    }

    if (total_neighbors > 0)
    {
        q_ct1
            .submit(
                [&](sycl::handler &cgh)
                { par_indices(indicesDev, gpu_helper_->gpu_vind_->ptr(), total_neighbors, cgh); })
            .wait_and_throw();
    }

    tbb::parallel_for(tbb::blocked_range<size_t>(0, total_neighbors),
                      [&](const tbb::blocked_range<size_t> &range)
                      {
                          for (size_t i = range.begin(); i < range.end(); ++i)
                          {
                              indices[i / indices.cols][i % indices.cols] = indicesDev[i];
                              dists[i / dists.cols][i % dists.cols] = distsDev[i];
                          }
                      });
    tbb::parallel_for(tbb::blocked_range<size_t>(0, countsDev.size() + 1),
                      [&](const tbb::blocked_range<size_t> &range)
                      {
                          for (size_t i = range.begin(); i < range.end(); ++i)
                          {
                              row_splits[i / row_splits.cols][i % row_splits.cols] =
                                  i == countsDev.size() ? total_neighbors : countsDev[i];
                          }
                      });

    return total_neighbors;
};

template <typename Distance>
int KDTreeDpcpp3dIndex<Distance>::radiusSearchGpuResident(const Matrix<ElementType> &queries,
                                                          Matrix<int> &indices, Matrix<int> &counts,
                                                          Matrix<DistanceType> &distance_scratch,
                                                          float radius,
                                                          const SearchParams &params) const
{
    return radiusSearchGpuResidentImpl(queries, indices, counts, distance_scratch, nullptr, radius,
                                       params);
}

template <typename Distance>
int KDTreeDpcpp3dIndex<Distance>::radiusSearchGpuResident(const Matrix<ElementType> &queries,
                                                          Matrix<int> &indices, Matrix<int> &counts,
                                                          Matrix<DistanceType> &distance_scratch,
                                                          const Matrix<DistanceType> &radii,
                                                          const SearchParams &params) const
{
    return radiusSearchGpuResidentImpl(queries, indices, counts, distance_scratch, &radii, 0.0f,
                                       params);
}

template <typename Distance>
int KDTreeDpcpp3dIndex<Distance>::radiusSearchGpuResidentImpl(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<int> &counts,
    Matrix<DistanceType> &distance_scratch, const Matrix<DistanceType> *radii, float radius,
    const SearchParams &params) const
{
    if (!params.matrices_in_gpu_ram)
        validateFiniteHostMatrix(queries, "query");
    if (queries.rows == 0)
        return 0;
    if (radii)
    {
        if (!params.matrices_in_gpu_ram)
            validateFiniteHostMatrix(*radii, "radius");
    }
    else
        validateRadius(radius);

    sycl::queue q_ct1 = gpu_helper_->queue;
    const int max_neighbors = params.max_neighbors;
    if (max_neighbors <= 0)
        throw FLANNException("Resident radius search requires a positive max_neighbors");
    if (indices.rows < queries.rows || indices.cols < static_cast<std::size_t>(max_neighbors) ||
        distance_scratch.rows < queries.rows ||
        distance_scratch.cols < static_cast<std::size_t>(max_neighbors) ||
        counts.rows * counts.cols < queries.rows)
    {
        throw FLANNException("Insufficient output capacity for resident radius search");
    }
    if (radii && radii->rows * radii->cols < queries.rows)
        throw FLANNException("Insufficient radius capacity for resident radius search");

    const int threads_per_block = q_ct1.get_device().is_cpu() ? 1 : 96;
    const int blocks_per_grid = (queries.rows + threads_per_block - 1) / threads_per_block;
    const int input_stride = queries.stride / sizeof(ElementType);
    const int output_stride = indices.stride / sizeof(int);
    if (distance_scratch.stride / sizeof(DistanceType) != output_stride)
        throw FLANNException("Resident radius index and distance strides differ");

    typename GpuDistance<Distance>::type distance;
    std::lock_guard<std::mutex> lock(gpu_helper_->flag_mutex_);
    int *invalid_flag_ptr =
        params.matrices_in_gpu_ram ? gpu_helper_->gpu_invalid_flag_->ptr() : nullptr;
    if (invalid_flag_ptr != nullptr)
        *invalid_flag_ptr = 0;

    sycl::event search_ev = q_ct1.submit(
        [&](sycl::handler &cgh)
        {
            auto gpu_splits = gpu_helper_->gpu_splits_->ptr();
            auto gpu_child1 = gpu_helper_->gpu_child1_->ptr();
            auto gpu_parent = gpu_helper_->gpu_parent_->ptr();
            auto gpu_aabb_min = gpu_helper_->gpu_aabb_min_->ptr();
            auto gpu_aabb_max = gpu_helper_->gpu_aabb_max_->ptr();
            auto gpu_points = gpu_helper_->gpu_points_->ptr();
            auto gpu_vind = gpu_helper_->gpu_vind_->ptr();
            auto query_data = queries.ptr();
            auto index_data = indices.ptr();
            auto distance_data = distance_scratch.ptr();
            auto count_data = counts.ptr();
            auto radius_data = radii ? radii->ptr() : nullptr;

            cgh.parallel_for(
                sycl::nd_range<3>(sycl::range<3>(1, 1, blocks_per_grid) *
                                      sycl::range<3>(1, 1, threads_per_block),
                                  sycl::range<3>(1, 1, threads_per_block)),
                [=](sycl::nd_item<3> item)
                {
                    const size_t tid =
                        item.get_local_range().get(2) * item.get_group(2) + item.get_local_id(2);
                    if (tid >= queries.rows)
                        return;
                    if (invalid_flag_ptr != nullptr && radius_data != nullptr)
                    {
                        const DistanceType r = radius_data[tid];
                        if (!sycl::isfinite(r))
                        {
                            sycl::atomic_ref<int, sycl::memory_order::relaxed,
                                             sycl::memory_scope::system,
                                             sycl::access::address_space::global_space>(
                                *invalid_flag_ptr)
                                .fetch_or(2);
                            return;
                        }
                    }
                    KdTreeDevicePrivate::nearestKernel(
                        gpu_splits, gpu_child1, gpu_parent, gpu_aabb_min, gpu_aabb_max, gpu_points,
                        query_data, input_stride, output_stride, index_data, distance_data,
                        queries.rows,
                        flann::device::FixedRadiusKnnResultSet<float>(radius, max_neighbors,
                                                                      count_data, radius_data),
                        item, distance, nullptr, invalid_flag_ptr, 0);
                    if (invalid_flag_ptr == nullptr ||
                        (sycl::isfinite(query_data[tid * input_stride]) &&
                         sycl::isfinite(query_data[tid * input_stride + 1]) &&
                         sycl::isfinite(query_data[tid * input_stride + 2])))
                    {
                        const int nfound = count_data[tid];
                        int *out = index_data + tid * output_stride;
                        for (int i = 0; i < nfound; ++i)
                        {
                            if (out[i] >= 0)
                                out[i] = gpu_vind[out[i]];
                        }
                    }
                });
        });

    std::vector<int> host_counts(queries.rows);
    q_ct1.copy(counts.ptr(), host_counts.data(), queries.rows, search_ev).wait_and_throw();
    if (invalid_flag_ptr != nullptr)
    {
        const int host_invalid = *invalid_flag_ptr;
        if ((host_invalid & 1) != 0)
            throw FLANNException("KD-tree oneAPI query values must be finite");
        if ((host_invalid & 2) != 0)
            throw FLANNException("KD-tree oneAPI radius values must be finite");
    }
    return std::accumulate(host_counts.begin(), host_counts.end(), 0);
}

//! used in the radius search to count the total number of neighbors
struct isNotMinusOne
{

    bool operator()(int i) { return i != -1; }
};

template <typename Distance> void KDTreeDpcpp3dIndex<Distance>::uploadTreeToGpu()
{
    delete gpu_helper_;
    gpu_helper_ = new GpuHelper(device_, queue_.get());
    sycl::queue &q = gpu_helper_->queue;

    DeviceArray<sycl::float4> tmp_points;
    const sycl::float4 *src_points = nullptr;
    sycl::event input_ready_event;

    const auto alloc_type = sycl::get_pointer_type(dataset_.ptr(), q.get_context());
    const bool device_accessible =
        (alloc_type == sycl::usm::alloc::device || alloc_type == sycl::usm::alloc::shared);

    if (get_param(index_params_, "input_is_gpu_float4", false))
    {
        assert(dataset_.cols == 3 && dataset_.stride == 4 * sizeof(float));
        if (device_accessible)
        {
            src_points = reinterpret_cast<const sycl::float4 *>(dataset_.ptr());
        }
        else
        {
            tmp_points.create(size_, DEVICE_MEMORY, &q);
            input_ready_event =
                q.memcpy(tmp_points.ptr(), dataset_.ptr(), size_ * sizeof(sycl::float4));
            src_points = tmp_points.ptr();
        }
    }
    else
    {
        tmp_points.create(size_, DEVICE_MEMORY, &q);
        sycl::float4 *dst_ptr = tmp_points.ptr();
        const std::size_t stride_elems = dataset_.stride / sizeof(ElementType);

        if (device_accessible)
        {
            const ElementType *src_raw = dataset_.ptr();
            input_ready_event =
                q.parallel_for(sycl::range<1>(size_),
                               [=](sycl::id<1> idx)
                               {
                                   const std::size_t base = idx[0] * stride_elems;
                                   dst_ptr[idx] = sycl::float4(src_raw[base], src_raw[base + 1],
                                                               src_raw[base + 2], 0.0f);
                               });
        }
        else
        {
            const std::size_t raw_elems = (size_ - 1) * stride_elems + dim_;
            DeviceArray<ElementType> raw_dev;
            raw_dev.create(raw_elems, DEVICE_MEMORY, &q);
            sycl::event copy_event =
                q.memcpy(raw_dev.ptr(), dataset_.ptr(), raw_elems * sizeof(ElementType));
            const ElementType *raw_ptr = raw_dev.ptr();
            input_ready_event = q.submit(
                [&](sycl::handler &cgh)
                {
                    cgh.depends_on(copy_event);
                    cgh.parallel_for(sycl::range<1>(size_),
                                     [=](sycl::id<1> idx)
                                     {
                                         const std::size_t base = idx[0] * stride_elems;
                                         dst_ptr[idx] =
                                             sycl::float4(raw_ptr[base], raw_ptr[base + 1],
                                                          raw_ptr[base + 2], 0.0f);
                                     });
                });
            // Keep raw_dev alive until unpack completes.
            input_ready_event.wait_and_throw();
        }
        src_points = tmp_points.ptr();
    }

    DeviceKdTreeBuilder builder(src_points, size_, leaf_max_size_, q);
    builder.buildTree(q, input_ready_event);
    builder.releaseTreeOwnership();

    gpu_helper_->gpu_splits_ = builder.splits_;
    gpu_helper_->gpu_aabb_min_ = builder.aabb_min_;
    gpu_helper_->gpu_aabb_max_ = builder.aabb_max_;
    gpu_helper_->gpu_child1_ = builder.child1_;
    gpu_helper_->gpu_parent_ = builder.parent_;
    gpu_helper_->gpu_vind_ = builder.index_x_;
    gpu_helper_->gpu_points_ = builder.sorted_points_;
}

template <typename Distance> void KDTreeDpcpp3dIndex<Distance>::clearGpuBuffers()
{
    delete gpu_helper_;
    gpu_helper_ = 0;
}

// explicit instantiations for distance-independent functions
template FLANN_ONEAPI_EXPORT void KDTreeDpcpp3dIndex<flann::L2<float>>::uploadTreeToGpu();

template FLANN_ONEAPI_EXPORT void KDTreeDpcpp3dIndex<flann::L2<float>>::clearGpuBuffers();

template FLANN_ONEAPI_EXPORT struct KDTreeDpcpp3dIndex<flann::L2<float>>::GpuHelper;

template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L2<float>>::knnSearchGpu(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<DistanceType> &dists,
    size_t knn, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT sycl::event KDTreeDpcpp3dIndex<flann::L2<float>>::knnSearchGpuAsync(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<DistanceType> &dists,
    size_t knn, const SearchParams &params, const std::vector<sycl::event> &deps) const;

template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L2<float>>::radiusSearchGpu(
    const Matrix<ElementType> &queries, std::vector<std::vector<int>> &indices,
    std::vector<std::vector<DistanceType>> &dists, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L2<float>>::radiusSearchGpu(
    const Matrix<ElementType> &queries, std::vector<int> &indices, std::vector<DistanceType> &dists,
    std::vector<int> &splits, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L2<float>>::radiusSearchGpu(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<DistanceType> &dists,
    Matrix<int> &splits, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L2<float>>::radiusSearchGpuResident(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<int> &counts,
    Matrix<DistanceType> &distance_scratch, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L2<float>>::radiusSearchGpuResident(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<int> &counts,
    Matrix<DistanceType> &distance_scratch, const Matrix<DistanceType> &radii,
    const SearchParams &params) const;

// explicit instantiations for distance-independent functions
template FLANN_ONEAPI_EXPORT void KDTreeDpcpp3dIndex<flann::L2_Simple<float>>::uploadTreeToGpu();

template FLANN_ONEAPI_EXPORT void KDTreeDpcpp3dIndex<flann::L2_Simple<float>>::clearGpuBuffers();

template FLANN_ONEAPI_EXPORT struct KDTreeDpcpp3dIndex<flann::L2_Simple<float>>::GpuHelper;

template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L2_Simple<float>>::knnSearchGpu(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<DistanceType> &dists,
    size_t knn, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT sycl::event
KDTreeDpcpp3dIndex<flann::L2_Simple<float>>::knnSearchGpuAsync(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<DistanceType> &dists,
    size_t knn, const SearchParams &params, const std::vector<sycl::event> &deps) const;

template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L2_Simple<float>>::radiusSearchGpu(
    const Matrix<ElementType> &queries, std::vector<std::vector<int>> &indices,
    std::vector<std::vector<DistanceType>> &dists, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L2_Simple<float>>::radiusSearchGpu(
    const Matrix<ElementType> &queries, std::vector<int> &indices, std::vector<DistanceType> &dists,
    std::vector<int> &splits, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L2_Simple<float>>::radiusSearchGpu(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<DistanceType> &dists,
    Matrix<int> &splits, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int
KDTreeDpcpp3dIndex<flann::L2_Simple<float>>::radiusSearchGpuResident(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<int> &counts,
    Matrix<DistanceType> &distance_scratch, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int
KDTreeDpcpp3dIndex<flann::L2_Simple<float>>::radiusSearchGpuResident(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<int> &counts,
    Matrix<DistanceType> &distance_scratch, const Matrix<DistanceType> &radii,
    const SearchParams &params) const;

// explicit instantiations for distance-independent functions
template FLANN_ONEAPI_EXPORT void KDTreeDpcpp3dIndex<flann::L1<float>>::uploadTreeToGpu();

template FLANN_ONEAPI_EXPORT void KDTreeDpcpp3dIndex<flann::L1<float>>::clearGpuBuffers();

template FLANN_ONEAPI_EXPORT struct KDTreeDpcpp3dIndex<flann::L1<float>>::GpuHelper;

template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L1<float>>::knnSearchGpu(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<DistanceType> &dists,
    size_t knn, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT sycl::event KDTreeDpcpp3dIndex<flann::L1<float>>::knnSearchGpuAsync(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<DistanceType> &dists,
    size_t knn, const SearchParams &params, const std::vector<sycl::event> &deps) const;

template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L1<float>>::radiusSearchGpu(
    const Matrix<ElementType> &queries, std::vector<std::vector<int>> &indices,
    std::vector<std::vector<DistanceType>> &dists, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L1<float>>::radiusSearchGpu(
    const Matrix<ElementType> &queries, std::vector<int> &indices, std::vector<DistanceType> &dists,
    std::vector<int> &splits, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L1<float>>::radiusSearchGpu(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<DistanceType> &dists,
    Matrix<int> &splits, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L1<float>>::radiusSearchGpuResident(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<int> &counts,
    Matrix<DistanceType> &distance_scratch, float radius, const SearchParams &params) const;
template FLANN_ONEAPI_EXPORT int KDTreeDpcpp3dIndex<flann::L1<float>>::radiusSearchGpuResident(
    const Matrix<ElementType> &queries, Matrix<int> &indices, Matrix<int> &counts,
    Matrix<DistanceType> &distance_scratch, const Matrix<DistanceType> &radii,
    const SearchParams &params) const;
} // namespace flann
