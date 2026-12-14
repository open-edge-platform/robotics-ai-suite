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
#ifndef FLANN_UTIL_DEVICE_RESULTSET_H
#define FLANN_UTIL_DEVICE_RESULTSET_H

#include <sycl/sycl.hpp>
#include "heap.h"
#include <limits>

inline float infinity()
{
    return std::numeric_limits<float>::infinity();
}

#ifndef INFINITY
#define INFINITY infinity()
#endif

namespace flann
{
namespace device
{
//! result set for the 1nn search. Doesn't do any global memory accesses on its own,
template <typename DistanceType> struct SingleResultSet
{
    int bestIndex;
    DistanceType bestDist;
    const DistanceType epsError;

    SingleResultSet(DistanceType eps) : bestIndex(-1), bestDist(INFINITY), epsError(eps) {}

    inline float worstDist() { return bestDist; }

    inline void insert(int index, DistanceType dist)
    {
        if (dist <= bestDist)
        {
            bestIndex = index;
            bestDist = dist;
        }
    }

    DistanceType *resultDist;
    int *resultIndex;

    inline void setResultLocation(DistanceType *dists, int *index, int thread, int stride)
    {
        resultDist = dists + thread * stride;
        resultIndex = index + thread * stride;
        if (stride != 1)
        {
            for (int i = 1; i < stride; i++)
            {
                resultDist[i] = INFINITY;
                resultIndex[i] = -1;
            }
        }
    }

    inline void finish()
    {
        resultDist[0] = bestDist;
        resultIndex[0] = bestIndex;
    }
};

template <typename DistanceType> struct GreaterThan
{

    bool operator()(DistanceType a, DistanceType b) { return a > b; }
};

// using this and the template uses 2 or 3 registers more than the direct implementation in the
// kNearestKernel, but there is no speed difference. Setting useHeap as a template parameter leads
// to a whole lot of things being optimized away by nvcc. Register counts are the same as when
// removing not-needed variables in explicit specializations and the "if( useHeap )" branches are
// eliminated at compile time. The downside of this: a bit more complex kernel launch code.
template <typename DistanceType, bool useHeap> struct KnnResultSet
{
    int foundNeighbors;
    DistanceType largestHeapDist;
    int maxDistIndex;
    const int k;
    const bool sorted;
    const DistanceType epsError;
    int tid;

    KnnResultSet(int knn, bool sortResults, DistanceType eps)
        : foundNeighbors(0), largestHeapDist(INFINITY), k(knn), sorted(sortResults), epsError(eps)
    {
    }

    //          __host__ __device__
    //          KnnResultSet(const KnnResultSet&
    //          o):foundNeighbors(o.foundNeighbors),largestHeapDist(o.largestHeapDist),k(o.k){ }

    inline DistanceType worstDist() { return largestHeapDist; }

    inline void insert(int index, DistanceType dist)
    {
        if (foundNeighbors < k)
        {
            resultDist[foundNeighbors] = dist;
            resultIndex[foundNeighbors] = index;
            // if
            // (tid<10&&(foundNeighbors==0||foundNeighbors==k-1))printf("[%d]%d,%4.2f\t",foundNeighbors,index,
            // dist);
            if (foundNeighbors == k - 1)
            {
                if (useHeap)
                {
                    flann::device::heap::make_heap(resultDist, resultIndex, k,
                                                   GreaterThan<DistanceType>());
                    largestHeapDist = resultDist[0];
                }
                else
                {
                    findLargestDistIndex();
                }
            }
            foundNeighbors++;
        }
        else if (dist < largestHeapDist)
        {
            if (useHeap)
            {
                resultDist[0] = dist;
                resultIndex[0] = index;
                flann::device::heap::sift_down(resultDist, resultIndex, 0, k,
                                               GreaterThan<DistanceType>());
                largestHeapDist = resultDist[0];
            }
            else
            {
                resultDist[maxDistIndex] = dist;
                resultIndex[maxDistIndex] = index;
                // if
                // (tid<10&&(foundNeighbors==0||foundNeighbors==k-1))printf("[%d]%d-%4.2f\t",maxDistIndex,index,
                // dist);
                findLargestDistIndex();
            }
        }
    }

    void findLargestDistIndex()
    {
        largestHeapDist = resultDist[0];
        maxDistIndex = 0;
        for (int i = 1; i < k; i++)
            if (resultDist[i] > largestHeapDist)
            {
                maxDistIndex = i;
                largestHeapDist = resultDist[i];
            }
    }

    float *resultDist;
    int *resultIndex;

    inline void setResultLocation(DistanceType *dists, int *index, int thread, int stride)
    {
        resultDist = dists + stride * thread;
        resultIndex = index + stride * thread;
        for (int i = 0; i < stride; i++)
        {
            resultDist[i] = INFINITY;
            resultIndex[i] = -1;
            //                  resultIndex[tid+i*blockDim.x]=-1;
            //                  resultDist[tid+i*blockDim.x]=INFINITY;
        }
        tid = thread;
    }

    inline void finish()
    {
        // if(tid<10)printf("++ tid=%d, knn=%d\n", tid, k);
        if (sorted)
        {
            if (!useHeap)
                flann::device::heap::make_heap(resultDist, resultIndex, k,
                                               GreaterThan<DistanceType>());
            for (int i = k - 1; i > 0; i--)
            {
                flann::device::swap(resultDist[0], resultDist[i]);
                flann::device::swap(resultIndex[0], resultIndex[i]);
                flann::device::heap::sift_down(resultDist, resultIndex, 0, i,
                                               GreaterThan<DistanceType>());
            }
        }
    }
};

template <typename DistanceType> struct CountingRadiusResultSet
{
    int count_;
    DistanceType radius_sq_;
    int max_neighbors_;

    CountingRadiusResultSet(DistanceType radius, int max_neighbors)
        : count_(0), radius_sq_(radius), max_neighbors_(max_neighbors)
    {
    }

    inline DistanceType worstDist() { return radius_sq_; }

    inline void insert(int index, float dist)
    {
        if (dist < radius_sq_)
        {
            count_++;
        }
    }

    int *resultIndex;

    inline void setResultLocation(DistanceType * /*dists*/, int *count, int thread, int stride)
    {
        resultIndex = count + thread * stride;
    }

    inline void finish()
    {
        if ((max_neighbors_ <= 0) || (count_ <= max_neighbors_))
            resultIndex[0] = count_;
        else
            resultIndex[0] = max_neighbors_;
    }
};

template <typename DistanceType, bool useHeap> struct RadiusKnnResultSet
{
    int foundNeighbors;
    DistanceType largestHeapDist;
    int maxDistElem;
    const int k;
    const bool sorted;
    const DistanceType radius_sq_;
    int *segment_starts_;
    //          int count_;

    RadiusKnnResultSet(DistanceType radius, int knn, int *segment_starts, bool sortResults)
        : foundNeighbors(0), largestHeapDist(radius), k(knn), sorted(sortResults),
          radius_sq_(radius), segment_starts_(segment_starts)
    {
    }

    //          __host__ __device__
    //          KnnResultSet(const KnnResultSet&
    //          o):foundNeighbors(o.foundNeighbors),largestHeapDist(o.largestHeapDist),k(o.k){ }

    inline DistanceType worstDist() { return largestHeapDist; }

    inline void insert(int index, DistanceType dist)
    {
        if (dist < radius_sq_)
        {
            if (foundNeighbors < k)
            {
                // printf("insert0 %d [%d] %4.2f\n", foundNeighbors, index, dist);
                resultDist[foundNeighbors] = dist;
                resultIndex[foundNeighbors] = index;
                foundNeighbors++;
                if (foundNeighbors == k /* && useHeap*/)
                {
                    if (useHeap)
                    {
                        flann::device::heap::make_heap(resultDist, resultIndex, k,
                                                       GreaterThan<DistanceType>());
                        largestHeapDist = resultDist[0];
                    }
                    else
                    {
                        findLargestDistIndex();
                    }
                }
            }
            else if (dist < largestHeapDist)
            {
                if (useHeap)
                {
                    resultDist[0] = dist;
                    resultIndex[0] = index;
                    flann::device::heap::sift_down(resultDist, resultIndex, 0, k,
                                                   GreaterThan<DistanceType>());
                    largestHeapDist = resultDist[0];
                }
                else
                {
                    // printf("insert1 %d [%d] %4.2f\n", maxDistElem, index, dist);
                    resultDist[maxDistElem] = dist;
                    resultIndex[maxDistElem] = index;
                    findLargestDistIndex();
                }
            }
        }
    }

    void findLargestDistIndex()
    {
        largestHeapDist = resultDist[0];
        maxDistElem = 0;
        for (int i = 1; i < foundNeighbors; i++)
            if (resultDist[i] > largestHeapDist)
            {
                maxDistElem = i;
                largestHeapDist = resultDist[i];
            }
    }

    DistanceType *resultDist;
    int *resultIndex;

    inline void setResultLocation(DistanceType *dists, int *index, int thread, int /*stride*/)
    {
        resultDist = dists + segment_starts_[thread];
        resultIndex = index + segment_starts_[thread];
    }

    inline void finish()
    {
        // printf("resultIndex1 [%d] %4.2f, [%d] %4.2f, [%d] %4.2f k=%d, %d\n", resultIndex[0],
        // resultDist[0], resultIndex[1], resultDist[1], resultIndex[2], resultDist[2], k,
        // foundNeighbors);
        if (sorted)
        {
            if (!useHeap)
                flann::device::heap::make_heap(resultDist, resultIndex, foundNeighbors,
                                               GreaterThan<DistanceType>());
            // printf("resultIndex2 [%d] %4.2f, [%d] %4.2f, [%d] %4.2f\n", resultIndex[0],
            // resultDist[0], resultIndex[1], resultDist[1], resultIndex[2], resultDist[2]);
            for (int i = foundNeighbors - 1; i > 0; i--)
            {
                flann::device::swap(resultDist[0], resultDist[i]);
                flann::device::swap(resultIndex[0], resultIndex[i]);
                flann::device::heap::sift_down(resultDist, resultIndex, 0, i,
                                               GreaterThan<DistanceType>());
            }
        }
    }
};

// Difference to RadiusKnnResultSet: Works like KnnResultSet, doesn't pack the results densely (as
// the RadiusResultSet does)
template <typename DistanceType, bool useHeap> struct KnnRadiusResultSet
{
    int foundNeighbors;
    DistanceType largestHeapDist;
    int maxDistIndex;
    const int k;
    const bool sorted;
    const DistanceType epsError;
    const DistanceType radius_sq;

    KnnRadiusResultSet(int knn, bool sortResults, DistanceType eps, DistanceType radius)
        : foundNeighbors(0), largestHeapDist(radius), k(knn), sorted(sortResults), epsError(eps),
          radius_sq(radius)
    {
    }

    //          __host__ __device__
    //          KnnResultSet(const KnnResultSet&
    //          o):foundNeighbors(o.foundNeighbors),largestHeapDist(o.largestHeapDist),k(o.k){ }

    inline DistanceType worstDist() { return largestHeapDist; }

    inline void insert(int index, DistanceType dist)
    {
        if (dist < largestHeapDist)
        {
            if (foundNeighbors < k)
            {
                resultDist[foundNeighbors] = dist;
                resultIndex[foundNeighbors] = index;
                if (foundNeighbors == k - 1)
                {
                    if (useHeap)
                    {
                        flann::device::heap::make_heap(resultDist, resultIndex, k,
                                                       GreaterThan<DistanceType>());
                        largestHeapDist = resultDist[0];
                    }
                    else
                    {
                        findLargestDistIndex();
                    }
                }
                foundNeighbors++;
            }
            else
            { // if( dist < largestHeapDist )
                if (useHeap)
                {
                    resultDist[0] = dist;
                    resultIndex[0] = index;
                    flann::device::heap::sift_down(resultDist, resultIndex, 0, k,
                                                   GreaterThan<DistanceType>());
                    largestHeapDist = resultDist[0];
                }
                else
                {
                    resultDist[maxDistIndex] = dist;
                    resultIndex[maxDistIndex] = index;
                    findLargestDistIndex();
                }
            }
        }
    }

    void findLargestDistIndex()
    {
        largestHeapDist = resultDist[0];
        maxDistIndex = 0;
        for (int i = 1; i < k; i++)
            if (resultDist[i] > largestHeapDist)
            {
                maxDistIndex = i;
                largestHeapDist = resultDist[i];
            }
    }

    DistanceType *resultDist;
    int *resultIndex;

    inline void setResultLocation(DistanceType *dists, int *index, int thread, int stride)
    {
        resultDist = dists + stride * thread;
        resultIndex = index + stride * thread;
        for (int i = 0; i < stride; i++)
        {
            resultDist[i] = INFINITY;
            resultIndex[i] = -1;
            //                  resultIndex[tid+i*blockDim.x]=-1;
            //                  resultDist[tid+i*blockDim.x]=INFINITY;
        }
    }

    inline void finish()
    {
        if (sorted)
        {
            if (!useHeap)
                flann::device::heap::make_heap(resultDist, resultIndex, k,
                                               GreaterThan<DistanceType>());
            for (int i = k - 1; i > 0; i--)
            {
                flann::device::swap(resultDist[0], resultDist[i]);
                flann::device::swap(resultIndex[0], resultIndex[i]);
                flann::device::heap::sift_down(resultDist, resultIndex, 0, i,
                                               GreaterThan<DistanceType>());
            }
        }
    }
};

template <typename DistanceType> struct FixedRadiusKnnResultSet
{
    int foundNeighbors;
    DistanceType largestDist;
    int largestDistIndex;
    const int k;
    DistanceType radius_sq_;
    const DistanceType *radii_;
    int *counts_;
    DistanceType *resultDist;
    int *resultIndex;

    FixedRadiusKnnResultSet(DistanceType radius, int knn, int *counts,
                            const DistanceType *radii = nullptr)
        : foundNeighbors(0), largestDist(radius), largestDistIndex(0), k(knn), radius_sq_(radius),
          radii_(radii), counts_(counts), resultDist(nullptr), resultIndex(nullptr)
    {
    }

    inline DistanceType worstDist() { return largestDist; }

    inline void insert(int index, DistanceType dist)
    {
        if (dist >= radius_sq_)
            return;
        if (foundNeighbors < k)
        {
            resultDist[foundNeighbors] = dist;
            resultIndex[foundNeighbors] = index;
            ++foundNeighbors;
            if (foundNeighbors == k)
                findLargestDistIndex();
        }
        else if (dist < largestDist)
        {
            resultDist[largestDistIndex] = dist;
            resultIndex[largestDistIndex] = index;
            findLargestDistIndex();
        }
    }

    inline void findLargestDistIndex()
    {
        largestDist = resultDist[0];
        largestDistIndex = 0;
        for (int index = 1; index < foundNeighbors; ++index)
        {
            if (resultDist[index] > largestDist)
            {
                largestDist = resultDist[index];
                largestDistIndex = index;
            }
        }
    }

    inline void setResultLocation(DistanceType *dists, int *indices, int thread, int stride)
    {
        if (radii_)
        {
            radius_sq_ = radii_[thread];
            largestDist = radius_sq_;
        }
        resultDist = dists + stride * thread;
        resultIndex = indices + stride * thread;
        counts_ += thread;
        for (int index = 0; index < stride; ++index)
        {
            resultDist[index] = radius_sq_;
            resultIndex[index] = -1;
        }
    }

    inline void finish() { counts_[0] = foundNeighbors; }
};

//! fills the radius output buffer.
//! IMPORTANT ASSERTION: ASSUMES THAT THERE IS ENOUGH SPACE FOR EVERY NEIGHBOR! IF THIS ISN'T
//! TRUE, USE KnnRadiusResultSet! (Otherwise, the neighbors of one element might overflow into the
//! next element, or past the buffer.)
template <typename DistanceType> struct RadiusResultSet
{
    DistanceType radius_sq_;
    int *segment_starts_;
    int count_;
    bool sorted_;

    RadiusResultSet(DistanceType radius, int *segment_starts, bool sorted)
        : radius_sq_(radius), segment_starts_(segment_starts), count_(0), sorted_(sorted)
    {
    }

    inline DistanceType worstDist() { return radius_sq_; }

    inline void insert(int index, DistanceType dist)
    {
        if (dist < radius_sq_)
        {
            resultIndex[count_] = index;
            resultDist[count_] = dist;
            count_++;
        }
    }

    int *resultIndex;
    DistanceType *resultDist;

    inline void setResultLocation(DistanceType *dists, int *index, int thread, int /*stride*/)
    {
        resultIndex = index + segment_starts_[thread];
        resultDist = dists + segment_starts_[thread];
    }

    inline void finish()
    {
        if (sorted_)
        {
            flann::device::heap::make_heap(resultDist, resultIndex, count_,
                                           GreaterThan<DistanceType>());
            for (int i = count_ - 1; i > 0; i--)
            {
                flann::device::swap(resultDist[0], resultDist[i]);
                flann::device::swap(resultIndex[0], resultIndex[i]);
                flann::device::heap::sift_down(resultDist, resultIndex, 0, i,
                                               GreaterThan<DistanceType>());
            }
        }
    }
};
} // namespace device
} // namespace flann

#endif
