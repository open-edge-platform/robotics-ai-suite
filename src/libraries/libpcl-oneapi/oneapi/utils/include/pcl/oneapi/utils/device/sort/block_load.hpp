/******************************************************************************
 * Copyright (c) 2011, Duane Merrill.  All rights reserved.
 * Copyright (c) 2011-2016, NVIDIA CORPORATION.  All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *     * Redistributions of source code must retain the above copyright
 *       notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above copyright
 *       notice, this list of conditions and the following disclaimer in the
 *       documentation and/or other materials provided with the distribution.
 *     * Neither the name of the NVIDIA CORPORATION nor the
 *       names of its contributors may be used to endorse or promote products
 *       derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL NVIDIA CORPORATION BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 ******************************************************************************/

/**
 * \file
 * Operations for reading linear tiles of data into the thread block.
 */

#pragma once

#include "util_type.hpp"

/******************************************************************/ /**
                                                                      * \name Blocked
                                                                      * arrangement I/O
                                                                      * (direct)
                                                                      *********************************************************************/
//@{

/**
 * \brief Load a linear segment of items into a blocked arrangement across the thread
 * block.
 *
 * \blocked
 *
 * \tparam T                    <b>[inferred]</b> The data type to load.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam InputIteratorT       <b>[inferred]</b> The random-access iterator type for
 * input \iterator.
 */
template <typename InputT,
          int ITEMS_PER_THREAD,
          typename InputIteratorT>
PCL_ONEAPI_ALWAYS_INLINE void
LoadDirectBlocked(
    int linear_tid,           ///< [in] A suitable 1D thread-identifier for the calling
                              ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                              ///< linear_tid</tt> for 2D thread blocks)
    InputIteratorT block_itr, ///< [in] The thread block's base input iterator
                              ///< for loading from
    InputT (&items)[ITEMS_PER_THREAD]) ///< [out] Data to load
{
// Load directly in thread-blocked order
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
    items[ITEM] = block_itr[(linear_tid * ITEMS_PER_THREAD) + ITEM];
  }
}

/**
 * \brief Load a linear segment of items into a blocked arrangement across the thread
 * block, guarded by range.
 *
 * \blocked
 *
 * \tparam T                    <b>[inferred]</b> The data type to load.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam InputIteratorT       <b>[inferred]</b> The random-access iterator type for
 * input \iterator.
 */
template <typename InputT,
          int ITEMS_PER_THREAD,
          typename InputIteratorT>
PCL_ONEAPI_ALWAYS_INLINE void
LoadDirectBlocked(
    int linear_tid,           ///< [in] A suitable 1D thread-identifier for the calling
                              ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                              ///< linear_tid</tt> for 2D thread blocks)
    InputIteratorT block_itr, ///< [in] The thread block's base input iterator
                              ///< for loading from
    InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
    int valid_items)                   ///< [in] Number of valid items to load
{

#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
    if ((linear_tid * ITEMS_PER_THREAD) + ITEM < valid_items) {
      items[ITEM] = block_itr[(linear_tid * ITEMS_PER_THREAD) + ITEM];
    }
  }
}

/**
 * \brief Load a linear segment of items into a blocked arrangement across the thread
 * block, guarded by range, with a fall-back assignment of out-of-bound elements..
 *
 * \blocked
 *
 * \tparam T                    <b>[inferred]</b> The data type to load.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam InputIteratorT       <b>[inferred]</b> The random-access iterator type for
 * input \iterator.
 */
template <typename InputT,
          typename DefaultT,
          int ITEMS_PER_THREAD,
          typename InputIteratorT>
PCL_ONEAPI_ALWAYS_INLINE void
LoadDirectBlocked(
    int linear_tid,           ///< [in] A suitable 1D thread-identifier for the calling
                              ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                              ///< linear_tid</tt> for 2D thread blocks)
    InputIteratorT block_itr, ///< [in] The thread block's base input iterator
                              ///< for loading from
    InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
    int valid_items,                   ///< [in] Number of valid items to load
    DefaultT oob_default) ///< [in] Default value to assign out-of-bound items
{
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++)
    items[ITEM] = oob_default;

  LoadDirectBlocked(linear_tid, block_itr, items, valid_items);
}

/**
 * \brief Load a linear segment of items into a striped arrangement across the thread
 * block.
 *
 * \striped
 *
 * \tparam BLOCK_THREADS        The thread block size in threads
 * \tparam T                    <b>[inferred]</b> The data type to load.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam InputIteratorT       <b>[inferred]</b> The random-access iterator type for
 * input \iterator.
 */
template <int BLOCK_THREADS,
          typename InputT,
          int ITEMS_PER_THREAD,
          typename InputIteratorT>
PCL_ONEAPI_ALWAYS_INLINE void
LoadDirectStriped(
    int linear_tid,           ///< [in] A suitable 1D thread-identifier for the calling
                              ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                              ///< linear_tid</tt> for 2D thread blocks)
    InputIteratorT block_itr, ///< [in] The thread block's base input iterator
                              ///< for loading from
    InputT (&items)[ITEMS_PER_THREAD]) ///< [out] Data to load
{
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
    items[ITEM] = block_itr[linear_tid + ITEM * BLOCK_THREADS];
  }
}

/**
 * \brief Load a linear segment of items into a striped arrangement across the thread
 * block, guarded by range
 *
 * \striped
 *
 * \tparam BLOCK_THREADS        The thread block size in threads
 * \tparam T                    <b>[inferred]</b> The data type to load.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam InputIteratorT       <b>[inferred]</b> The random-access iterator type for
 * input \iterator.
 */
template <int BLOCK_THREADS,
          typename InputT,
          int ITEMS_PER_THREAD,
          typename InputIteratorT>
PCL_ONEAPI_ALWAYS_INLINE void
LoadDirectStriped(
    int linear_tid,           ///< [in] A suitable 1D thread-identifier for the calling
                              ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                              ///< linear_tid</tt> for 2D thread blocks)
    InputIteratorT block_itr, ///< [in] The thread block's base input iterator
                              ///< for loading from
    InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
    int valid_items)                   ///< [in] Number of valid items to load
{
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
    if (linear_tid + (ITEM * BLOCK_THREADS) < valid_items) {
      items[ITEM] = block_itr[linear_tid + ITEM * BLOCK_THREADS];
    }
  }
}

/**
 * \brief Load a linear segment of items into a striped arrangement across the thread
 * block, guarded by range, with a fall-back assignment of out-of-bound elements.
 *
 * \striped
 *
 * \tparam BLOCK_THREADS        The thread block size in threads
 * \tparam T                    <b>[inferred]</b> The data type to load.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam InputIteratorT       <b>[inferred]</b> The random-access iterator type for
 * input \iterator.
 */
template <int BLOCK_THREADS,
          typename InputT,
          typename DefaultT,
          int ITEMS_PER_THREAD,
          typename InputIteratorT>
PCL_ONEAPI_ALWAYS_INLINE void
LoadDirectStriped(
    int linear_tid,           ///< [in] A suitable 1D thread-identifier for the calling
                              ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                              ///< linear_tid</tt> for 2D thread blocks)
    InputIteratorT block_itr, ///< [in] The thread block's base input iterator
                              ///< for loading from
    InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
    int valid_items,                   ///< [in] Number of valid items to load
    DefaultT oob_default) ///< [in] Default value to assign out-of-bound items
{
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++)
    items[ITEM] = oob_default;

  LoadDirectStriped<BLOCK_THREADS>(linear_tid, block_itr, items, valid_items);
}

/**
 * \brief Load a linear segment of items into a warp-striped arrangement across the
 * thread block.
 *
 * \warpstriped
 *
 * \par Usage Considerations
 * The number of threads in the thread block must be a multiple of the architecture's
 * warp size.
 *
 * \tparam T                    <b>[inferred]</b> The data type to load.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam InputIteratorT       <b>[inferred]</b> The random-access iterator type for
 * input \iterator.
 */
template <typename InputT,
          int ITEMS_PER_THREAD,
          typename InputIteratorT,
          int LOG_SUBGROUP = 4>
SYCL_EXTERNAL PCL_ONEAPI_ALWAYS_INLINE void
LoadDirectWarpStriped(
    int linear_tid,           ///< [in] A suitable 1D thread-identifier for the calling
                              ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                              ///< linear_tid</tt> for 2D thread blocks)
    InputIteratorT block_itr, ///< [in] The thread block's base input iterator
                              ///< for loading from
    InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
    int log_subgroup)
{
  int subgroup_threads = 1 << log_subgroup;
  int tid = linear_tid & (subgroup_threads - 1);
  int wid = linear_tid >> log_subgroup;
  int warp_offset = wid * subgroup_threads * ITEMS_PER_THREAD;

// Load directly in warp-striped order
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
    new (&items[ITEM]) InputT(block_itr[warp_offset + tid + (ITEM * subgroup_threads)]);
  }
}

/**
 * \brief Load a linear segment of items into a warp-striped arrangement across the
 * thread block, guarded by range
 *
 * \warpstriped
 *
 * \par Usage Considerations
 * The number of threads in the thread block must be a multiple of the architecture's
 * warp size.
 *
 * \tparam T                    <b>[inferred]</b> The data type to load.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam InputIteratorT       <b>[inferred]</b> The random-access iterator type for
 * input \iterator.
 */
template <typename InputT,
          int ITEMS_PER_THREAD,
          typename InputIteratorT,
          int LOG_SUBGROUP = 4>
SYCL_EXTERNAL PCL_ONEAPI_ALWAYS_INLINE void
LoadDirectWarpStriped(
    int linear_tid,           ///< [in] A suitable 1D thread-identifier for the calling
                              ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                              ///< linear_tid</tt> for 2D thread blocks)
    InputIteratorT block_itr, ///< [in] The thread block's base input iterator
                              ///< for loading from
    InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
    int valid_items,                   ///< [in] Number of valid items to load
    int log_subgroup)
{
  int subgroup_threads = 1 << log_subgroup;
  int tid = linear_tid & (subgroup_threads - 1);
  int wid = linear_tid >> log_subgroup;
  int warp_offset = wid * subgroup_threads * ITEMS_PER_THREAD;

// Load directly in warp-striped order
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
    if (warp_offset + tid + (ITEM * subgroup_threads) < valid_items) {
      new (&items[ITEM])
          InputT(block_itr[warp_offset + tid + (ITEM * subgroup_threads)]);
    }
  }
}

/**
 * \brief Load a linear segment of items into a warp-striped arrangement across the
 * thread block, guarded by range, with a fall-back assignment of out-of-bound elements.
 *
 * \warpstriped
 *
 * \par Usage Considerations
 * The number of threads in the thread block must be a multiple of the architecture's
 * warp size.
 *
 * \tparam T                    <b>[inferred]</b> The data type to load.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam InputIteratorT       <b>[inferred]</b> The random-access iterator type for
 * input \iterator.
 */
template <typename InputT,
          typename DefaultT,
          int ITEMS_PER_THREAD,
          typename InputIteratorT,
          int LOG_SUBGROUP = 4>
SYCL_EXTERNAL PCL_ONEAPI_ALWAYS_INLINE void
LoadDirectWarpStriped(
    int linear_tid,           ///< [in] A suitable 1D thread-identifier for the calling
                              ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                              ///< linear_tid</tt> for 2D thread blocks)
    InputIteratorT block_itr, ///< [in] The thread block's base input iterator
                              ///< for loading from
    InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
    int valid_items,                   ///< [in] Number of valid items to load
    DefaultT oob_default, ///< [in] Default value to assign out-of-bound items
    int log_subgroup)
{
// Load directly in warp-striped order
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++)
    items[ITEM] = oob_default;

  LoadDirectWarpStriped(linear_tid, block_itr, items, valid_items, log_subgroup);
}

//-----------------------------------------------------------------------------
// Generic BlockLoad abstraction
//-----------------------------------------------------------------------------

/**
 * \brief BlockLoadAlgorithm enumerates alternative algorithms for BlockLoad to read a
 * linear segment of data from memory into a blocked arrangement across a thread block.
 */
enum BlockLoadAlgorithm {
  /**
   * \par Overview
   *
   * A [<em>blocked arrangement</em>](index.html#sec5sec3) of data is read
   * directly from memory.
   *
   * \par Performance Considerations
   * The utilization of memory transactions (coalescing) decreases as the
   * access stride between threads increases (i.e., the number items per thread).
   */
  BLOCK_LOAD_DIRECT,

  /**
   * \par Overview
   *
   * A [<em>striped arrangement</em>](index.html#sec5sec3) of data is read
   * directly from memory.
   *
   * \par Performance Considerations
   * The utilization of memory transactions (coalescing) doesn't depend on
   * the number of items per thread.
   */
  BLOCK_LOAD_STRIPED,
};

/**
 * \brief The BlockLoad class provides [<em>collective</em>](index.html#sec0) data
 * movement methods for loading a linear segment of items from memory into a
 * [<em>blocked arrangement</em>](index.html#sec5sec3) across a thread block.
 * ![](block_load_logo.png)
 * \ingroup BlockModule
 * \ingroup UtilIo
 *
 * \tparam InputT               The data type to read into (which must be convertible
 * from the input iterator's value type).
 * \tparam BLOCK_DIM_X          The thread block length in threads along the X dimension
 * \tparam ITEMS_PER_THREAD     The number of consecutive items partitioned onto each
 * thread.
 * \tparam ALGORITHM            <b>[optional]</b> BlockLoadAlgorithm tuning policy.
 * default: BLOCK_LOAD_DIRECT.
 * \tparam SUBGROUP_TIME_SLICING    <b>[optional]</b> Whether or not only one warp's
 * worth of shared memory should be allocated and time-sliced among block-warps during
 * any load-related data transpositions (versus each warp having its own storage).
 * (default: false)
 * \tparam BLOCK_DIM_Y          <b>[optional]</b> The thread block length in threads
 * along the Y dimension (default: 1)
 *
 * \par Overview
 * - The BlockLoad class provides a single data movement abstraction that can be
 * specialized to implement different BlockLoadAlgorithm strategies.  This facilitates
 * different performance policies for different architectures, data types, granularity
 * sizes, etc.
 * - BlockLoad can be optionally specialized by different data movement strategies:
 *   -# <b>BLOCK_LOAD_DIRECT</b>.  A [<em>blocked arrangement</em>](index.html#sec5sec3)
 *      of data is read directly from memory.  [More...](\ref BlockLoadAlgorithm)
 *    -# <b>BLOCK_LOAD_STRIPED,</b>.  A [<em>striped
 * arrangement</em>](index.html#sec5sec3) of data is read directly from memory.
 * [More...](\ref BlockLoadAlgorithm)
 * - \rowmajor
 */
template <typename InputT,
          int BLOCK_DIM_X,
          int ITEMS_PER_THREAD,
          BlockLoadAlgorithm ALGORITHM = BLOCK_LOAD_DIRECT,
          int BLOCK_DIM_Y = 1,
          int BLOCK_DIM_Z = 1>
class BlockLoad {
private:
  /******************************************************************************
   * Constants and typed definitions
   ******************************************************************************/

  /// Constants
  enum {
    /// The thread block size in threads
    BLOCK_THREADS = BLOCK_DIM_X * BLOCK_DIM_Y * BLOCK_DIM_Z,
  };

  /******************************************************************************
   * Algorithmic variants
   ******************************************************************************/

  /// Load helper
  template <BlockLoadAlgorithm _POLICY, int DUMMY>
  struct LoadInternal;

  /**
   * BLOCK_LOAD_DIRECT specialization of load helper
   */
  template <int DUMMY>
  struct LoadInternal<BLOCK_LOAD_DIRECT, DUMMY> {
    /// Shared memory storage layout type
    typedef NullType TempStorage;

    /// Linear thread-id
    int linear_tid;

    /// Constructor
    PCL_ONEAPI_ALWAYS_INLINE
    LoadInternal(TempStorage& /*temp_storage*/, int linear_tid) : linear_tid(linear_tid)
    {}

    /// Load a linear segment of items from memory
    template <typename InputIteratorT>
    PCL_ONEAPI_ALWAYS_INLINE void
    Load(InputIteratorT block_itr,          ///< [in] The thread block's base input
                                            ///< iterator for loading from
         InputT (&items)[ITEMS_PER_THREAD]) ///< [out] Data to load
    {
      LoadDirectBlocked(linear_tid, block_itr, items);
    }

    /// Load a linear segment of items from memory, guarded by range
    template <typename InputIteratorT>
    PCL_ONEAPI_ALWAYS_INLINE void
    Load(InputIteratorT block_itr,          ///< [in] The thread block's base input
                                            ///< iterator for loading from
         InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
         int valid_items)                   ///< [in] Number of valid items to load
    {
      LoadDirectBlocked(linear_tid, block_itr, items, valid_items);
    }

    /// Load a linear segment of items from memory, guarded by range, with a fall-back
    /// assignment of out-of-bound elements
    template <typename InputIteratorT, typename DefaultT>
    PCL_ONEAPI_ALWAYS_INLINE void
    Load(InputIteratorT block_itr,          ///< [in] The thread block's base input
                                            ///< iterator for loading from
         InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
         int valid_items,                   ///< [in] Number of valid items to load
         DefaultT oob_default)              ///< [in] Default value to assign
                                            ///< out-of-bound items
    {
      LoadDirectBlocked(linear_tid, block_itr, items, valid_items, oob_default);
    }
  };

  /**
   * BLOCK_LOAD_STRIPED specialization of load helper
   */
  template <int DUMMY>
  struct LoadInternal<BLOCK_LOAD_STRIPED, DUMMY> {
    /// Shared memory storage layout type
    typedef NullType TempStorage;

    /// Linear thread-id
    int linear_tid;

    /// Constructor
    PCL_ONEAPI_ALWAYS_INLINE
    LoadInternal(TempStorage& /*temp_storage*/, int linear_tid) : linear_tid(linear_tid)
    {}

    /// Load a linear segment of items from memory
    template <typename InputIteratorT>
    PCL_ONEAPI_ALWAYS_INLINE void
    Load(InputIteratorT block_itr,          ///< [in] The thread block's base input
                                            ///< iterator for loading from
         InputT (&items)[ITEMS_PER_THREAD]) ///< [out] Data to load
    {
      LoadDirectStriped<BLOCK_THREADS>(linear_tid, block_itr, items);
    }

    /// Load a linear segment of items from memory, guarded by range
    template <typename InputIteratorT>
    PCL_ONEAPI_ALWAYS_INLINE void
    Load(InputIteratorT block_itr,          ///< [in] The thread block's base input
                                            ///< iterator for loading from
         InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
         int valid_items)                   ///< [in] Number of valid items to load
    {
      LoadDirectStriped<BLOCK_THREADS>(linear_tid, block_itr, items, valid_items);
    }

    /// Load a linear segment of items from memory, guarded by range, with a fall-back
    /// assignment of out-of-bound elements
    template <typename InputIteratorT, typename DefaultT>
    PCL_ONEAPI_ALWAYS_INLINE void
    Load(InputIteratorT block_itr,          ///< [in] The thread block's base input
                                            ///< iterator for loading from
         InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
         int valid_items,                   ///< [in] Number of valid items to load
         DefaultT oob_default)              ///< [in] Default value to assign
                                            ///< out-of-bound items
    {
      LoadDirectStriped<BLOCK_THREADS>(
          linear_tid, block_itr, items, valid_items, oob_default);
    }
  };

  /******************************************************************************
   * Type definitions
   ******************************************************************************/

  /// Internal load implementation to use
  typedef LoadInternal<ALGORITHM, 0> InternalLoad;

  /// Shared memory storage layout type
  typedef typename InternalLoad::TempStorage _TempStorage;

  /******************************************************************************
   * Thread fields
   ******************************************************************************/

  /// Thread reference to shared storage
  _TempStorage& temp_storage;

  /// Linear thread-id
  int linear_tid;

public:
  struct TempStorage : Uninitialized<_TempStorage> {};

  /******************************************************************/ /**
                                                                        * \name
                                                                        * Collective
                                                                        * constructors
                                                                        *********************************************************************/
  //@{

  /**
   * \brief Collective constructor using the specified memory allocation as temporary
   * storage.
   */
  PCL_ONEAPI_ALWAYS_INLINE
  BlockLoad(TempStorage& temp_storage,
            sycl::nd_item<2> item_ct1) ///< [in] Reference to memory allocation
                                       ///< having layout type TempStorage
  : temp_storage(temp_storage.Alias())
  , linear_tid(RowMajorTid(BLOCK_DIM_X, BLOCK_DIM_Y, item_ct1))
  {}

  //@}  end member group
  /******************************************************************/ /**
                                                                        * \name Data
                                                                        * movement
                                                                        *********************************************************************/
  //@{

  /**
   * \brief Load a linear segment of items from memory.
   *
   */
  template <typename InputIteratorT>
  PCL_ONEAPI_ALWAYS_INLINE void
  Load(InputIteratorT block_itr,          ///< [in] The thread block's base input
                                          ///< iterator for loading from
       InputT (&items)[ITEMS_PER_THREAD]) ///< [out] Data to load
  {
    InternalLoad(temp_storage, linear_tid).Load(block_itr, items);
  }

  /**
   * \brief Load a linear segment of items from memory, guarded by range.
   *
   */
  template <typename InputIteratorT>
  PCL_ONEAPI_ALWAYS_INLINE void
  Load(InputIteratorT block_itr,          ///< [in] The thread block's base input
                                          ///< iterator for loading from
       InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
       int valid_items)                   ///< [in] Number of valid items to load
  {
    InternalLoad(temp_storage, linear_tid).Load(block_itr, items, valid_items);
  }

  /**
   * \brief Load a linear segment of items from memory, guarded by range, with a
   * fall-back assignment of out-of-bound elements
   *
   */
  template <typename InputIteratorT, typename DefaultT>
  PCL_ONEAPI_ALWAYS_INLINE void
  Load(InputIteratorT block_itr,          ///< [in] The thread block's base input
                                          ///< iterator for loading from
       InputT (&items)[ITEMS_PER_THREAD], ///< [out] Data to load
       int valid_items,                   ///< [in] Number of valid items to load
       DefaultT oob_default) ///< [in] Default value to assign out-of-bound items
  {
    InternalLoad(temp_storage, linear_tid)
        .Load(block_itr, items, valid_items, oob_default);
  }

  //@}  end member group
};
