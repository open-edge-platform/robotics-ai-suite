/******************************************************************************
 * Copyright (c) 2011, Duane Merrill.  All rights reserved.
 * Copyright (c) 2011-2018, NVIDIA CORPORATION.  All rights reserved.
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
 * Operations for writing linear segments of data from the thread block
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
 * \brief Store a blocked arrangement of items across a thread block into a linear
 * segment of items.
 *
 * \blocked
 *
 * \tparam T                    <b>[inferred]</b> The data type to store.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam OutputIteratorT      <b>[inferred]</b> The random-access iterator type for
 * output \iterator.
 */
template <typename T,
          int ITEMS_PER_THREAD,
          typename OutputIteratorT>
PCL_ONEAPI_ALWAYS_INLINE void
StoreDirectBlocked(
    int linear_tid,            ///< [in] A suitable 1D thread-identifier for the calling
                               ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                               ///< linear_tid</tt> for 2D thread blocks)
    OutputIteratorT block_itr, ///< [in] The thread block's base output iterator
                               ///< for storing to
    T (&items)[ITEMS_PER_THREAD]) ///< [in] Data to store
{
  OutputIteratorT thread_itr = block_itr + (linear_tid * ITEMS_PER_THREAD);

// Store directly in thread-blocked order
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
    thread_itr[ITEM] = items[ITEM];
  }
}

/**
 * \brief Store a blocked arrangement of items across a thread block into a linear
 * segment of items, guarded by range
 *
 * \blocked
 *
 * \tparam T                    <b>[inferred]</b> The data type to store.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam OutputIteratorT      <b>[inferred]</b> The random-access iterator type for
 * output \iterator.
 */
template <typename T,
          int ITEMS_PER_THREAD,
          typename OutputIteratorT>
PCL_ONEAPI_ALWAYS_INLINE void
StoreDirectBlocked(
    int linear_tid,            ///< [in] A suitable 1D thread-identifier for the calling
                               ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                               ///< linear_tid</tt> for 2D thread blocks)
    OutputIteratorT block_itr, ///< [in] The thread block's base output iterator
                               ///< for storing to
    T (&items)[ITEMS_PER_THREAD], ///< [in] Data to store
    int valid_items)              ///< [in] Number of valid items to write
{
  OutputIteratorT thread_itr = block_itr + (linear_tid * ITEMS_PER_THREAD);

// Store directly in thread-blocked order
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
    if (ITEM + (linear_tid * ITEMS_PER_THREAD) < valid_items) {
      thread_itr[ITEM] = items[ITEM];
    }
  }
}

/**
 * \brief Store a striped arrangement of data across the thread block into a linear
 * segment of items.
 *
 * \striped
 *
 * \tparam BLOCK_THREADS        The thread block size in threads
 * \tparam T                    <b>[inferred]</b> The data type to store.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam OutputIteratorT      <b>[inferred]</b> The random-access iterator type for
 * output \iterator.
 */
template <int BLOCK_THREADS,
          typename T,
          int ITEMS_PER_THREAD,
          typename OutputIteratorT>
PCL_ONEAPI_ALWAYS_INLINE void
StoreDirectStriped(
    int linear_tid,            ///< [in] A suitable 1D thread-identifier for the calling
                               ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                               ///< linear_tid</tt> for 2D thread blocks)
    OutputIteratorT block_itr, ///< [in] The thread block's base output iterator
                               ///< for storing to
    T (&items)[ITEMS_PER_THREAD]) ///< [in] Data to store
{
  OutputIteratorT thread_itr = block_itr + linear_tid;

// Store directly in striped order
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
    thread_itr[(ITEM * BLOCK_THREADS)] = items[ITEM];
  }
}

/**
 * \brief Store a striped arrangement of data across the thread block into a linear
 * segment of items, guarded by range
 *
 * \striped
 *
 * \tparam BLOCK_THREADS        The thread block size in threads
 * \tparam T                    <b>[inferred]</b> The data type to store.
 * \tparam ITEMS_PER_THREAD     <b>[inferred]</b> The number of consecutive items
 * partitioned onto each thread.
 * \tparam OutputIteratorT      <b>[inferred]</b> The random-access iterator type for
 * output \iterator.
 */
template <int BLOCK_THREADS,
          typename T,
          int ITEMS_PER_THREAD,
          typename OutputIteratorT>
PCL_ONEAPI_ALWAYS_INLINE void
StoreDirectStriped(
    int linear_tid,            ///< [in] A suitable 1D thread-identifier for the calling
                               ///< thread (e.g., <tt>(threadIdx.y * blockDim.x) +
                               ///< linear_tid</tt> for 2D thread blocks)
    OutputIteratorT block_itr, ///< [in] The thread block's base output iterator
                               ///< for storing to
    T (&items)[ITEMS_PER_THREAD], ///< [in] Data to store
    int valid_items)              ///< [in] Number of valid items to write
{
  OutputIteratorT thread_itr = block_itr + linear_tid;

// Store directly in striped order
#pragma unroll
  for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
    if ((ITEM * BLOCK_THREADS) + linear_tid < valid_items) {
      thread_itr[(ITEM * BLOCK_THREADS)] = items[ITEM];
    }
  }
}

//-----------------------------------------------------------------------------
// Generic BlockStore abstraction
//-----------------------------------------------------------------------------

/**
 * \brief BlockStoreAlgorithm enumerates alternative algorithms for BlockStore to write
 * a blocked arrangement of items across a thread block to a linear segment of memory.
 */
enum BlockStoreAlgorithm {
  /**
   * \par Overview
   *
   * A [<em>blocked arrangement</em>](index.html#sec5sec3) of data is written
   * directly to memory.
   *
   * \par Performance Considerations
   * - The utilization of memory transactions (coalescing) decreases as the
   *   access stride between threads increases (i.e., the number items per thread).
   */
  BLOCK_STORE_DIRECT,

  /**
   * \par Overview
   * A [<em>striped arrangement</em>](index.html#sec5sec3) of data is written
   * directly to memory.
   *
   * \par Performance Considerations
   * The utilization of memory transactions (coalescing) remains high regardless
   * of items written per thread.
   */
  BLOCK_STORE_STRIPED,
};

/**
 * \brief The BlockStore class provides [<em>collective</em>](index.html#sec0) data
 * movement methods for writing a [<em>blocked arrangement</em>](index.html#sec5sec3) of
 * items partitioned across a thread block to a linear segment of memory.
 * ![](block_store_logo.png)
 * \ingroup BlockModule
 * \ingroup UtilIo
 *
 * \tparam T                    The type of data to be written.
 * \tparam BLOCK_DIM_X          The thread block length in threads along the X dimension
 * \tparam ITEMS_PER_THREAD     The number of consecutive items partitioned onto each
 * thread.
 * \tparam ALGORITHM            <b>[optional]</b> BlockStoreAlgorithm tuning policy
 * enumeration.  default: BLOCK_STORE_DIRECT.
 * \tparam BLOCK_DIM_Y          <b>[optional]</b> The thread block length in threads
 * along the Y dimension (default: 1)
 * \tparam BLOCK_DIM_Z          <b>[optional]</b> The thread block length in threads
 * along the Z dimension (default: 1)
 * \tparam LEGACY_PTX_ARCH      <b>[optional]</b> Unused.
 *
 * \par Overview
 * - The BlockStore class provides a single data movement abstraction that can be
 * specialized to implement different BlockStoreAlgorithm strategies.  This facilitates
 * different performance policies for different architectures, data types, granularity
 * sizes, etc.
 * - BlockStore can be optionally specialized by different data movement strategies:
 *   -# <b>BLOCK_STORE_DIRECT</b>.  A [<em>blocked
 * arrangement</em>](index.html#sec5sec3) of data is written directly to memory.
 * [More...](\ref BlockStoreAlgorithm)
 *   -# <b>BLOCK_STORE_STRIPED</b>.  A [<em>striped
 * arrangement</em>](index.html#sec5sec3) of data is written directly to memory.
 * [More...](\ref BlockStoreAlgorithm)
 * - \rowmajor
 */
template <typename T,
          int BLOCK_DIM_X,
          int ITEMS_PER_THREAD,
          BlockStoreAlgorithm ALGORITHM = BLOCK_STORE_DIRECT,
          int BLOCK_DIM_Y = 1,
          int BLOCK_DIM_Z = 1>
class BlockStore {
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

  /// Store helper
  template <BlockStoreAlgorithm _POLICY, int DUMMY>
  struct StoreInternal;

  /**
   * BLOCK_STORE_DIRECT specialization of store helper
   */
  template <int DUMMY>
  struct StoreInternal<BLOCK_STORE_DIRECT, DUMMY> {
    /// Shared memory storage layout type
    typedef NullType TempStorage;

    /// Linear thread-id
    int linear_tid;

    /// Constructor
    PCL_ONEAPI_ALWAYS_INLINE
    StoreInternal(TempStorage& /*temp_storage*/, int linear_tid)
    : linear_tid(linear_tid)
    {}

    /// Store items into a linear segment of memory
    template <typename OutputIteratorT>
    PCL_ONEAPI_ALWAYS_INLINE void
    Store(OutputIteratorT block_itr,    ///< [in] The thread block's base
                                        ///< output iterator for storing to
          T (&items)[ITEMS_PER_THREAD]) ///< [in] Data to store
    {
      StoreDirectBlocked(linear_tid, block_itr, items);
    }

    /// Store items into a linear segment of memory, guarded by range
    template <typename OutputIteratorT>
    PCL_ONEAPI_ALWAYS_INLINE void
    Store(OutputIteratorT block_itr,    ///< [in] The thread block's base
                                        ///< output iterator for storing to
          T (&items)[ITEMS_PER_THREAD], ///< [in] Data to store
          int valid_items)              ///< [in] Number of valid items to write
    {
      StoreDirectBlocked(linear_tid, block_itr, items, valid_items);
    }
  };

  /**
   * BLOCK_STORE_STRIPED specialization of store helper
   */
  template <int DUMMY>
  struct StoreInternal<BLOCK_STORE_STRIPED, DUMMY> {
    /// Shared memory storage layout type
    typedef NullType TempStorage;

    /// Linear thread-id
    int linear_tid;

    /// Constructor
    PCL_ONEAPI_ALWAYS_INLINE
    StoreInternal(TempStorage& /*temp_storage*/, int linear_tid)
    : linear_tid(linear_tid)
    {}

    /// Store items into a linear segment of memory
    template <typename OutputIteratorT>
    PCL_ONEAPI_ALWAYS_INLINE void
    Store(OutputIteratorT block_itr,    ///< [in] The thread block's base
                                        ///< output iterator for storing to
          T (&items)[ITEMS_PER_THREAD]) ///< [in] Data to store
    {
      StoreDirectStriped<BLOCK_THREADS>(linear_tid, block_itr, items);
    }

    /// Store items into a linear segment of memory, guarded by range
    template <typename OutputIteratorT>
    PCL_ONEAPI_ALWAYS_INLINE void
    Store(OutputIteratorT block_itr,    ///< [in] The thread block's base
                                        ///< output iterator for storing to
          T (&items)[ITEMS_PER_THREAD], ///< [in] Data to store
          int valid_items)              ///< [in] Number of valid items to write
    {
      StoreDirectStriped<BLOCK_THREADS>(linear_tid, block_itr, items, valid_items);
    }
  };

  /******************************************************************************
   * Type definitions
   ******************************************************************************/

  /// Internal load implementation to use
  typedef StoreInternal<ALGORITHM, 0> InternalStore;

  /// Shared memory storage layout type
  typedef typename InternalStore::TempStorage _TempStorage;

  /******************************************************************************
   * Thread fields
   ******************************************************************************/

  /// Thread reference to shared storage
  _TempStorage& temp_storage;

  /// Linear thread-id
  int linear_tid;

public:
  /// \smemstorage{BlockStore}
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
  BlockStore(TempStorage& temp_storage,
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
   * \brief Store items into a linear segment of memory, guarded by range.
   *
   */
  template <typename OutputIteratorT>
  PCL_ONEAPI_ALWAYS_INLINE void
  Store(OutputIteratorT block_itr,    ///< [out] The thread block's base output
                                      ///< iterator for storing to
        T (&items)[ITEMS_PER_THREAD], ///< [in] Data to store
        int valid_items)              ///< [in] Number of valid items to write
  {
    InternalStore(temp_storage, linear_tid).Store(block_itr, items, valid_items);
  }

  //@}  end member group
};
