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

#ifndef FLANN_KDTREE_DPCPP_3D_INDEX_H_
#define FLANN_KDTREE_DPCPP_3D_INDEX_H_
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <vector>
#include <sycl/sycl.hpp>
#include "flann/general.h"
#include "flann/algorithms/nn_index.h"
#include "flann/util/matrix.h"
#include "flann/util/result_set.h"
#include "flann/util/heap.h"
#include "flann/util/allocator.h"
#include "flann/util/random.h"
#include "flann/util/saving.h"
#include "flann/util/params.h"
#include "flann/defines.h"
#include "kdtree_dpcpp_3d_index_params.h"
#ifdef FLANN_ONEAPI_EXPORT
#undef FLANN_ONEAPI_EXPORT
#endif
#ifdef WIN32
/* win32 dll export/import directives */
#ifdef FLANN_ONEAPI_EXPORTS
#define FLANN_ONEAPI_EXPORT __declspec(dllexport)
#elif defined(FLANN_ONEAPI_STATIC)
#define FLANN_ONEAPI_EXPORT
#else
#define FLANN_ONEAPI_EXPORT __declspec(dllimport)
#endif
#else
/* linux needs nothing */
#define FLANN_EXPORT
#define FLANN_ONEAPI_EXPORT
#endif

namespace flann
{

/**
 * Device KD Tree.
 * Tree is built with GPU assistance and search is performed on the GPU, too.
 *
 * Usually faster than the CPU search for data (and query) sets larger than 250000-300000 points,
 * depending on your CPU and GPU.
 */
template <typename Distance> class KDTreeDpcpp3dIndex : public NNIndex<Distance>
{
  public:
    typedef typename Distance::ElementType ElementType;
    typedef typename Distance::ResultType DistanceType;

    typedef NNIndex<Distance> BaseClass;
    typedef bool needs_kdtree_distance;

    /**
     * KDTree constructor
     *
     * Params:
     *          inputData = dataset with the input features
     *          params = parameters passed to the kdtree algorithm
     */
    KDTreeDpcpp3dIndex(const Matrix<ElementType> &inputData,
                       const IndexParams &params = KDTreeDpcpp3dIndexParams(),
                       Distance d = Distance())
        : BaseClass(params, d), dataset_(inputData), leaf_count_(0), node_count_(0),
          current_node_count_(0), queue_(nullptr)
    {
        size_ = dataset_.rows;
        dim_ = dataset_.cols;

        int dim_param = get_param(params, "dim", -1);
        if (dim_param > 0)
            dim_ = dim_param;
        leaf_max_size_ = get_param(params, "leaf_max_size", 10);
        assert(dim_ == 3);
        device_ = get_param(params, "device", std::string("GPU"));
        gpu_helper_ = 0;
    }

    KDTreeDpcpp3dIndex(const Matrix<ElementType> &inputData, const sycl::queue &queue,
                       const IndexParams &params = KDTreeDpcpp3dIndexParams(),
                       Distance d = Distance())
        : KDTreeDpcpp3dIndex(inputData, params, d)
    {
        queue_ = std::make_shared<sycl::queue>(queue);
    }

    KDTreeDpcpp3dIndex(const KDTreeDpcpp3dIndex &) = delete;
    KDTreeDpcpp3dIndex &operator=(const KDTreeDpcpp3dIndex &) = delete;

    /**
     * Standard destructor
     */
    ~KDTreeDpcpp3dIndex()
    {
        delete[] data_.ptr();
        clearGpuBuffers();
    }

    BaseClass *clone() const
    {
        throw FLANNException("KDTreeDpcpp3dIndex cloning is not implemented");
    }

    /**
     * Builds the index
     */
    void buildIndex()
    {
        if (size_ == 0)
            throw FLANNException("KD-tree oneAPI index requires a non-empty dataset");
        if (leaf_max_size_ <= 0 || static_cast<size_t>(leaf_max_size_) > size_)
            throw FLANNException(
                "KD-tree oneAPI leaf_max_size must be between 1 and the dataset size");

        leaf_count_ = 0;
        node_count_ = 0;

        delete[] data_.ptr();
        data_ = Matrix<ElementType>();
        uploadTreeToGpu();
    }

    flann_algorithm_t getType() const { return FLANN_INDEX_KDTREE_ONEAPI; }

    void removePoint(size_t index)
    {
        throw FLANNException("removePoint not implemented for this index type!");
    }

    ElementType *getPoint(size_t id) { return dataset_[id]; }

    void saveIndex(FILE *stream) { throw FLANNException("Index saving not implemented!"); }

    void loadIndex(FILE *stream) { throw FLANNException("Index loading not implemented!"); }

    size_t veclen() const { return dim_; }

    /**
     * Computes the inde memory usage
     * Returns: memory used by the index
     * TODO: return system or gpu RAM or both?
     */
    int usedMemory() const
    {
        //         return tree_.size()*sizeof(Node)+dataset_.rows*sizeof(int);  // pool memory and
        //         vind array memory
        return 0;
    }

    using KnnMatrixReturnType = decltype(std::declval<const BaseClass *>()->knnSearch(
        std::declval<const Matrix<ElementType> &>(), std::declval<Matrix<int> &>(),
        std::declval<Matrix<DistanceType> &>(), std::declval<size_t>(),
        std::declval<const SearchParams &>()));

    /**
     * \brief Perform k-nearest neighbor search
     * \param[in] queries The query points for which to find the nearest neighbors
     * \param[out] indices The indices of the nearest neighbors found
     * \param[out] dists Distances to the nearest neighbors found
     * \param[in] knn Number of nearest neighbors to return
     * \param[in] params Search parameters
     */
    KnnMatrixReturnType knnSearch(const Matrix<ElementType> &queries, Matrix<int> &indices,
                                  Matrix<DistanceType> &dists, size_t knn,
                                  const SearchParams &params) const
    {
        knnSearchGpu(queries, indices, dists, knn, params);
        return static_cast<KnnMatrixReturnType>(knn * queries.rows);
    }

    /**
     * \brief Perform k-nearest neighbor search
     * \param[in] queries The query points for which to find the nearest neighbors
     * \param[out] indices The indices of the nearest neighbors found
     * \param[out] dists Distances to the nearest neighbors found
     * \param[in] knn Number of nearest neighbors to return
     * \param[in] params Search parameters
     */
    int knnSearch(const Matrix<ElementType> &queries, std::vector<std::vector<int>> &indices,
                  std::vector<std::vector<DistanceType>> &dists, size_t knn,
                  const SearchParams &params) const
    {
        knnSearchGpu(queries, indices, dists, knn, params);
        return knn * queries.rows; // hack...
    }

    int knnSearch(const Matrix<ElementType> &queries, std::vector<int> &indices,
                  std::vector<DistanceType> &dists, size_t knn, const SearchParams &params) const
    {
        knnSearchGpu(queries, indices, dists, knn, params);
        return knn * queries.rows; // hack...
    }

    /**
     * \brief Perform k-nearest neighbor search
     * \param[in] queries The query points for which to find the nearest neighbors
     * \param[out] indices The indices of the nearest neighbors found
     * \param[out] dists Distances to the nearest neighbors found
     * \param[in] knn Number of nearest neighbors to return
     * \param[in] params Search parameters
     */
    int knnSearchGpu(const Matrix<ElementType> &queries, Matrix<int> &indices,
                     Matrix<DistanceType> &dists, size_t knn, const SearchParams &params) const;

    /**
     * \brief Perform asynchronous k-nearest neighbor search on GPU-resident matrices
     * \param[in] queries GPU-resident query points (params.matrices_in_gpu_ram must be true)
     * \param[out] indices GPU-resident output indices
     * \param[out] dists GPU-resident output distances
     * \param[in] knn Number of nearest neighbors to return
     * \param[in] params Search parameters (must have matrices_in_gpu_ram == true)
     * \param[in] deps Optional SYCL events that must complete before the search kernel runs
     * \return SYCL event representing completion of the search kernel
     */
    sycl::event knnSearchGpuAsync(const Matrix<ElementType> &queries, Matrix<int> &indices,
                                  Matrix<DistanceType> &dists, size_t knn,
                                  const SearchParams &params,
                                  const std::vector<sycl::event> &deps = {}) const;

    int knnSearchGpu(const Matrix<ElementType> &queries, std::vector<std::vector<int>> &indices,
                     std::vector<std::vector<DistanceType>> &dists, size_t knn,
                     const SearchParams &params) const
    {
        flann::Matrix<int> ind(new int[knn * queries.rows], queries.rows, knn);
        flann::Matrix<DistanceType> dist(new DistanceType[knn * queries.rows], queries.rows, knn);
        knnSearchGpu(queries, ind, dist, knn, params);
        indices.resize(queries.rows);
        dists.resize(queries.rows);
        int rows = queries.rows;
        for (size_t i = 0; i < rows; i++)
        {
            indices[i].resize(knn);
            dists[i].resize(knn);
            for (size_t j = 0; j < knn; j++)
            {
                indices[i][j] = ind[i][j];
                dists[i][j] = dist[i][j];
            }
        }
        delete[] ind.ptr();
        delete[] dist.ptr();

        return knn * queries.rows; // hack...
    }

    int knnSearchGpu(const Matrix<ElementType> &queries, std::vector<int> &indices,
                     std::vector<DistanceType> &dists, size_t knn, const SearchParams &params) const
    {
        flann::Matrix<int> ind(new int[knn * queries.rows], queries.rows, knn);
        flann::Matrix<DistanceType> dist(new DistanceType[knn * queries.rows], queries.rows, knn);
        knnSearchGpu(queries, ind, dist, knn, params);

        indices.resize(knn * queries.rows);
        dists.resize(knn * queries.rows);
        int rows = queries.rows;
        for (size_t i = 0; i < rows; i++)
        {
            for (size_t j = 0; j < knn; j++)
            {
                indices[i * knn + j] = ind[i][j];
                dists[i * knn + j] = dist[i][j];
            }
        }
        delete[] ind.ptr();
        delete[] dist.ptr();

        return knn * queries.rows; // hack...
    }

    int radiusSearch(const Matrix<ElementType> &queries, std::vector<std::vector<int>> &indices,
                     std::vector<std::vector<DistanceType>> &dists, float radius,
                     const SearchParams &params) const
    {
        return radiusSearchGpu(queries, indices, dists, radius, params);
    }

    int radiusSearch(const Matrix<ElementType> &queries, std::vector<int> &indices,
                     std::vector<DistanceType> &dists, std::vector<int> &row_split, float radius,
                     const SearchParams &params) const
    {
        return radiusSearchGpu(queries, indices, dists, row_split, radius, params);
    }

    int radiusSearch(const Matrix<ElementType> &queries, Matrix<int> &indices,
                     Matrix<DistanceType> &dists, Matrix<int> &row_split, float radius,
                     const SearchParams &params) const
    {
        return radiusSearchGpu(queries, indices, dists, row_split, radius, params);
    }

    int radiusSearchResident(const Matrix<ElementType> &queries, Matrix<int> &indices,
                             Matrix<int> &counts, Matrix<DistanceType> &distance_scratch,
                             float radius, const SearchParams &params) const
    {
        return radiusSearchGpuResident(queries, indices, counts, distance_scratch, radius, params);
    }

    int radiusSearchResident(const Matrix<ElementType> &queries, Matrix<int> &indices,
                             Matrix<int> &counts, Matrix<DistanceType> &distance_scratch,
                             const Matrix<DistanceType> &radii, const SearchParams &params) const
    {
        return radiusSearchGpuResident(queries, indices, counts, distance_scratch, radii, params);
    }

    int radiusSearchGpu(const Matrix<ElementType> &queries, std::vector<std::vector<int>> &indices,
                        std::vector<std::vector<DistanceType>> &dists, float radius,
                        const SearchParams &params) const;

    int radiusSearchGpu(const Matrix<ElementType> &queries, std::vector<int> &indices,
                        std::vector<DistanceType> &dists, std::vector<int> &row_splits,
                        float radius, const SearchParams &params) const;

    int radiusSearchGpu(const Matrix<ElementType> &queries, Matrix<int> &indices,
                        Matrix<DistanceType> &dists, Matrix<int> &row_splits, float radius,
                        const SearchParams &params) const;

    int radiusSearchGpuResident(const Matrix<ElementType> &queries, Matrix<int> &indices,
                                Matrix<int> &counts, Matrix<DistanceType> &distance_scratch,
                                float radius, const SearchParams &params) const;

    int radiusSearchGpuResident(const Matrix<ElementType> &queries, Matrix<int> &indices,
                                Matrix<int> &counts, Matrix<DistanceType> &distance_scratch,
                                const Matrix<DistanceType> &radii,
                                const SearchParams &params) const;

    /**
     * Not implemented, since it is only used by single-element searches.
     * (but is needed b/c it is abstract in the base class)
     */
    void findNeighbors(ResultSet<DistanceType> &result, const ElementType *vec,
                       const SearchParams &searchParams) const
    {
    }

  protected:
    int radiusSearchGpuResidentImpl(const Matrix<ElementType> &queries, Matrix<int> &indices,
                                    Matrix<int> &counts, Matrix<DistanceType> &distance_scratch,
                                    const Matrix<DistanceType> *radii, float radius,
                                    const SearchParams &params) const;

    void buildIndexImpl() { /* nothing to do here */ }

    void freeIndex() { /* nothing to do here */ }

  private:
    static void validateFiniteHostMatrix(const Matrix<ElementType> &matrix, const char *name)
    {
        for (size_t row = 0; row < matrix.rows; ++row)
        {
            for (size_t column = 0; column < matrix.cols; ++column)
            {
                if (!std::isfinite(matrix[row][column]))
                    throw FLANNException(std::string("KD-tree oneAPI ") + name +
                                         " values must be finite");
            }
        }
    }

    static void validateRadius(float radius)
    {
        if (!std::isfinite(radius) || radius < 0.0f)
            throw FLANNException("KD-tree oneAPI radius must be finite and non-negative");
    }

    void validateFiniteMatrix(const Matrix<ElementType> &matrix, const char *name) const;

    sycl::event launchKnnKernel(const ElementType *q_ptr, int *idx_ptr, DistanceType *dist_ptr,
                                size_t query_rows, int istride, int ostride, size_t knn,
                                const SearchParams &params, int *invalid_flag_ptr,
                                const std::vector<sycl::event> &deps) const;

    void uploadTreeToGpu();

    void clearGpuBuffers();

    struct GpuHelper;

    GpuHelper *gpu_helper_;

    const Matrix<ElementType> dataset_;

    int leaf_max_size_;

    int leaf_count_;
    int node_count_;
    //! used by convertTreeToGpuFormat
    int current_node_count_;

    /**
     *  Array of indices to vectors in the dataset.
     */
    std::vector<int> vind_;

    Matrix<ElementType> data_;

    size_t dim_;

    std::string device_;

    std::shared_ptr<sycl::queue> queue_;

    USING_BASECLASS_SYMBOLS
}; // class KDTreeDpcpp3dIndex

template <typename Distance> using KDTreeOneAPI3dIndex = KDTreeDpcpp3dIndex<Distance>;

} // namespace flann

#endif // FLANN_KDTREE_DPCPP_3D_INDEX_H_
