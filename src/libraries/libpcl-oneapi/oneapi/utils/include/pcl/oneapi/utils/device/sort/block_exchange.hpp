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
 * The BlockExchange class provides [<em>collective</em>](index.html#sec0) methods for
 * rearranging data partitioned across a thread block.
 */

#pragma once

#include "util_type.hpp"

/**
 * \brief The BlockExchange class provides [<em>collective</em>](index.html#sec0)
 * methods for rearranging data partitioned across a thread block.
 * ![](transpose_logo.png)
 * \ingroup BlockModule
 *
 * \tparam T                    The data type to be exchanged.
 * \tparam BLOCK_DIM_X          The thread block length in threads along the X dimension
 * \tparam ITEMS_PER_THREAD     The number of items partitioned onto each thread.
 * \tparam SUBGROUP_TIME_SLICING    <b>[optional]</b> When \p true, only use enough
 * shared memory for a single subgroup's worth of tile data, time-slicing the block-wide
 * exchange over multiple synchronized rounds.  Yields a smaller memory footprint at the
 * expense of decreased parallelism.  (Default: false)
 * \tparam BLOCK_DIM_Y          <b>[optional]</b> The thread block length in threads
 * along the Y dimension (default: 1)
 *
 * \par Overview
 * - It is commonplace for blocks of threads to rearrange data items between
 *   threads.  For example, the device-accessible memory subsystem prefers access
 * patterns where data items are "striped" across threads (where consecutive threads
 * access consecutive items), yet most block-wide operations prefer a "blocked"
 * partitioning of items across threads (where consecutive items belong to a single
 * thread).
 * - BlockExchange supports the following types of data exchanges:
 *   - Transposing between [<em>blocked</em>](index.html#sec5sec3) and
 * [<em>striped</em>](index.html#sec5sec3) arrangements
 *   - Transposing between [<em>blocked</em>](index.html#sec5sec3) and
 * [<em>subgroup-striped</em>](index.html#sec5sec3) arrangements
 *   - Scattering ranked items to a [<em>blocked arrangement</em>](index.html#sec5sec3)
 *   - Scattering ranked items to a [<em>striped arrangement</em>](index.html#sec5sec3)
 * - \rowmajor
 */
template <typename InputT,
          int BLOCK_DIM_X,
          int ITEMS_PER_THREAD,
          int LOG_SUBGROUP,
          bool SUBGROUP_TIME_SLICING = false,
          int BLOCK_DIM_Y = 1>
class BlockExchange {
private:
  /******************************************************************************
   * Constants
   ******************************************************************************/

  /// Constants
  enum {
    /// The thread block size in threads
    BLOCK_THREADS = BLOCK_DIM_X * BLOCK_DIM_Y,

    LOG_SUBGROUP_THREADS = LOG_SUBGROUP,
    SUBGROUP_THREADS = 1 << LOG_SUBGROUP_THREADS,
    SUBGROUPS = (BLOCK_THREADS + SUBGROUP_THREADS - 1) / SUBGROUP_THREADS,

    TILE_ITEMS = BLOCK_THREADS * ITEMS_PER_THREAD,

    TIME_SLICES = (SUBGROUP_TIME_SLICING) ? SUBGROUPS : 1,

    TIME_SLICED_THREADS = (SUBGROUP_TIME_SLICING)
                              ? ONEAPI_MIN(BLOCK_THREADS, SUBGROUP_THREADS)
                              : BLOCK_THREADS,
    TIME_SLICED_ITEMS = TIME_SLICED_THREADS * ITEMS_PER_THREAD,

    SUBGROUP_TIME_SLICED_THREADS = ONEAPI_MIN(BLOCK_THREADS, SUBGROUP_THREADS),
    SUBGROUP_TIME_SLICED_ITEMS = SUBGROUP_TIME_SLICED_THREADS * ITEMS_PER_THREAD,
  };

  /******************************************************************************
   * Type definitions
   ******************************************************************************/

  /// Shared memory storage layout type
  struct PCL_ONEAPI_ALIGN(16) _TempStorage {
    InputT buff[TIME_SLICED_ITEMS];
  };

public:
  /// \smemstorage{BlockExchange}
  struct TempStorage : Uninitialized<_TempStorage> {};

private:
  /******************************************************************************
   * Thread fields
   ******************************************************************************/

  /// Shared storage reference
  _TempStorage& temp_storage;

  /// Linear thread-id
  unsigned int linear_tid;
  unsigned int lane_id;
  unsigned int subgroup_id;
  unsigned int subgroup_offset;

  sycl::nd_item<2> item_ct1;

  /******************************************************************************
   * Utility methods
   ******************************************************************************/

  /// Internal storage allocator
  PCL_ONEAPI_ALWAYS_INLINE _TempStorage&
  PrivateStorage(_TempStorage* private_storage)
  {

    return (*private_storage);
  }

  /**
   * Exchanges data items annotated by rank into <em>blocked</em> arrangement.
   * Specialized for no timeslicing.
   */
  template <typename OutputT, typename OffsetT>
  PCL_ONEAPI_ALWAYS_INLINE void
  ScatterToBlocked(
      InputT (&input_items)[ITEMS_PER_THREAD], ///< [in] Items to exchange,
                                               ///< converting between
                                               ///< <em>blocked</em> and
                                               ///< <em>striped</em> arrangements.
      OutputT (
          &output_items)[ITEMS_PER_THREAD], ///< [out] Items to exchange, converting
                                            ///< between <em>blocked</em> and
                                            ///< <em>striped</em> arrangements.
      OffsetT (&ranks)[ITEMS_PER_THREAD],   ///< [in] Corresponding scatter ranks
      Int2Type<false> /*time_slicing*/)
  {
#pragma unroll
    for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
      int item_offset = ranks[ITEM];
      temp_storage.buff[item_offset] = input_items[ITEM];
    }

    CTA_SYNC(item_ct1);

#pragma unroll
    for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
      int item_offset = (linear_tid * ITEMS_PER_THREAD) + ITEM;
      output_items[ITEM] = temp_storage.buff[item_offset];
    }
  }

  /**
   * Exchanges data items annotated by rank into <em>blocked</em> arrangement.
   * Specialized for subgroup-timeslicing.
   */
  template <typename OutputT, typename OffsetT>
  PCL_ONEAPI_ALWAYS_INLINE void
  ScatterToBlocked(
      InputT (&input_items)[ITEMS_PER_THREAD], ///< [in] Items to exchange,
                                               ///< converting between
                                               ///< <em>blocked</em> and
                                               ///< <em>striped</em> arrangements.
      OutputT (
          &output_items)[ITEMS_PER_THREAD], ///< [out] Items to exchange, converting
                                            ///< between <em>blocked</em> and
                                            ///< <em>striped</em> arrangements.
      OffsetT ranks[ITEMS_PER_THREAD],      ///< [in] Corresponding scatter ranks
      Int2Type<true> /*time_slicing*/)
  {
    InputT temp_items[ITEMS_PER_THREAD];

#pragma unroll
    for (int SLICE = 0; SLICE < TIME_SLICES; SLICE++) {
      CTA_SYNC(item_ct1);

      const int SLICE_OFFSET = TIME_SLICED_ITEMS * SLICE;

#pragma unroll
      for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
        int item_offset = ranks[ITEM] - SLICE_OFFSET;
        if ((item_offset >= 0) && (item_offset < SUBGROUP_TIME_SLICED_ITEMS)) {
          temp_storage.buff[item_offset] = input_items[ITEM];
        }
      }

      CTA_SYNC(item_ct1);

      if (subgroup_id == SLICE) {
#pragma unroll
        for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
          int item_offset = (lane_id * ITEMS_PER_THREAD) + ITEM;
          temp_items[ITEM] = temp_storage.buff[item_offset];
        }
      }
    }

// Copy
#pragma unroll
    for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
      output_items[ITEM] = temp_items[ITEM];
    }
  }

  /**
   * Exchanges data items annotated by rank into <em>striped</em> arrangement.
   * Specialized for no timeslicing.
   */
  template <typename OutputT, typename OffsetT>
  PCL_ONEAPI_ALWAYS_INLINE void
  ScatterToStriped(
      InputT (&input_items)[ITEMS_PER_THREAD], ///< [in] Items to exchange,
                                               ///< converting between
                                               ///< <em>blocked</em> and
                                               ///< <em>striped</em> arrangements.
      OutputT (
          &output_items)[ITEMS_PER_THREAD], ///< [out] Items to exchange, converting
                                            ///< between <em>blocked</em> and
                                            ///< <em>striped</em> arrangements.
      OffsetT (&ranks)[ITEMS_PER_THREAD],   ///< [in] Corresponding scatter ranks
      Int2Type<false> /*time_slicing*/)
  {
#pragma unroll
    for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
      int item_offset = ranks[ITEM];
      temp_storage.buff[item_offset] = input_items[ITEM];
    }

    CTA_SYNC(item_ct1);

#pragma unroll
    for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
      int item_offset = int(ITEM * BLOCK_THREADS) + linear_tid;
      output_items[ITEM] = temp_storage.buff[item_offset];
    }
  }
  /**
   * Exchanges data items annotated by rank into <em>striped</em> arrangement.
   * Specialized for subgroup-timeslicing.
   */
  template <typename OutputT, typename OffsetT>
  PCL_ONEAPI_ALWAYS_INLINE void
  ScatterToStriped(
      InputT (&input_items)[ITEMS_PER_THREAD], ///< [in] Items to exchange,
                                               ///< converting between
                                               ///< <em>blocked</em> and
                                               ///< <em>striped</em> arrangements.
      OutputT (
          &output_items)[ITEMS_PER_THREAD], ///< [out] Items to exchange, converting
                                            ///< between <em>blocked</em> and
                                            ///< <em>striped</em> arrangements.
      OffsetT (&ranks)[ITEMS_PER_THREAD],   ///< [in] Corresponding scatter ranks
      Int2Type<true> /*time_slicing*/)
  {
    InputT temp_items[ITEMS_PER_THREAD];

#pragma unroll
    for (int SLICE = 0; SLICE < TIME_SLICES; SLICE++) {
      const int SLICE_OFFSET = SLICE * TIME_SLICED_ITEMS;
      const int SLICE_OOB = SLICE_OFFSET + TIME_SLICED_ITEMS;

      CTA_SYNC(item_ct1);

#pragma unroll
      for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
        int item_offset = ranks[ITEM] - SLICE_OFFSET;
        if ((item_offset >= 0) && (item_offset < SUBGROUP_TIME_SLICED_ITEMS)) {
          temp_storage.buff[item_offset] = input_items[ITEM];
        }
      }

      CTA_SYNC(item_ct1);

#pragma unroll
      for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
        // Read a strip of items
        const int STRIP_OFFSET = ITEM * BLOCK_THREADS;
        const int STRIP_OOB = STRIP_OFFSET + BLOCK_THREADS;

        if ((SLICE_OFFSET < STRIP_OOB) && (SLICE_OOB > STRIP_OFFSET)) {
          int item_offset = STRIP_OFFSET + linear_tid - SLICE_OFFSET;
          if ((item_offset >= 0) && (item_offset < TIME_SLICED_ITEMS)) {
            temp_items[ITEM] = temp_storage.buff[item_offset];
          }
        }
      }
    }

// Copy
#pragma unroll
    for (int ITEM = 0; ITEM < ITEMS_PER_THREAD; ITEM++) {
      output_items[ITEM] = temp_items[ITEM];
    }
  }

public:
  /******************************************************************/ /**
                                                                        * \name
                                                                        * Collective
                                                                        * constructors
                                                                        *********************************************************************/
  //@{

  /**
   * \brief Collective constructor using a private static allocation of shared memory as
   * temporary storage.
   */
  PCL_ONEAPI_ALWAYS_INLINE
  BlockExchange(sycl::nd_item<2> item_ct1, _TempStorage* private_storage)
  : temp_storage(PrivateStorage(private_storage))
  , linear_tid(RowMajorTid(BLOCK_DIM_X, BLOCK_DIM_Y, item_ct1))
  , subgroup_id((SUBGROUPS == 1) ? 0 : linear_tid / SUBGROUP_THREADS)
  , lane_id(LaneId(item_ct1))
  , subgroup_offset(subgroup_id * SUBGROUP_TIME_SLICED_ITEMS)
  {}

  /**
   * \brief Collective constructor using the specified memory allocation as temporary
   * storage.
   */
  PCL_ONEAPI_ALWAYS_INLINE
  BlockExchange(TempStorage& temp_storage,
                sycl::nd_item<2> item_ct1) ///< [in] Reference to memory allocation
                                           ///< having layout type TempStorage
  : temp_storage(temp_storage.Alias())
  , linear_tid(RowMajorTid(BLOCK_DIM_X, BLOCK_DIM_Y, item_ct1))
  , lane_id(LaneId(item_ct1))
  , subgroup_id((SUBGROUPS == 1) ? 0 : linear_tid / SUBGROUP_THREADS)
  , subgroup_offset(subgroup_id * SUBGROUP_TIME_SLICED_ITEMS)
  , item_ct1(item_ct1)
  {}

  //@}  end member group
  /******************************************************************/ /**
                                                                        * \name Scatter
                                                                        * exchanges
                                                                        *********************************************************************/
  //@{

  /**
   * \brief Exchanges data items annotated by rank into <em>blocked</em> arrangement.
   *
   * \par
   * - \smemreuse
   *
   * \tparam OffsetT                              <b>[inferred]</b> Signed integer type
   * for local offsets
   */
  template <typename OutputT, typename OffsetT>
  PCL_ONEAPI_ALWAYS_INLINE void
  ScatterToBlocked(
      InputT (&input_items)[ITEMS_PER_THREAD], ///< [in] Items to exchange,
                                               ///< converting between
                                               ///< <em>striped</em> and
                                               ///< <em>blocked</em> arrangements.
      OutputT (
          &output_items)[ITEMS_PER_THREAD], ///< [out] Items from exchange, converting
                                            ///< between <em>striped</em> and
                                            ///< <em>blocked</em> arrangements.
      OffsetT (&ranks)[ITEMS_PER_THREAD])   ///< [in] Corresponding scatter ranks
  {
    ScatterToBlocked(
        input_items, output_items, ranks, Int2Type<SUBGROUP_TIME_SLICING>());
  }

  //@}  end member group

  template <typename OffsetT>
  PCL_ONEAPI_ALWAYS_INLINE void
  ScatterToBlocked(
      InputT (&items)[ITEMS_PER_THREAD],  ///< [in-out] Items to exchange,
                                          ///< converting between <em>striped</em>
                                          ///< and <em>blocked</em> arrangements.
      OffsetT (&ranks)[ITEMS_PER_THREAD]) ///< [in] Corresponding scatter ranks
  {
    ScatterToBlocked(items, items, ranks);
  }

  /**
   * \brief Exchanges data items annotated by rank into <em>striped</em> arrangement.
   *
   * \par
   * - \smemreuse
   *
   * \tparam OffsetT                              <b>[inferred]</b> Signed integer type
   * for local offsets
   */
  template <typename OutputT, typename OffsetT>
  PCL_ONEAPI_ALWAYS_INLINE void
  ScatterToStriped(
      InputT (&input_items)[ITEMS_PER_THREAD], ///< [in] Items to exchange,
                                               ///< converting between
                                               ///< <em>striped</em> and
                                               ///< <em>blocked</em> arrangements.
      OutputT (
          &output_items)[ITEMS_PER_THREAD], ///< [out] Items from exchange, converting
                                            ///< between <em>striped</em> and
                                            ///< <em>blocked</em> arrangements.
      OffsetT (&ranks)[ITEMS_PER_THREAD])   ///< [in] Corresponding scatter ranks
  {
    ScatterToStriped(
        input_items, output_items, ranks, Int2Type<SUBGROUP_TIME_SLICING>());
  }

  template <typename OffsetT>
  PCL_ONEAPI_ALWAYS_INLINE void
  ScatterToStriped(
      InputT (&items)[ITEMS_PER_THREAD],  ///< [in-out] Items to exchange,
                                          ///< converting between <em>striped</em>
                                          ///< and <em>blocked</em> arrangements.
      OffsetT (&ranks)[ITEMS_PER_THREAD]) ///< [in] Corresponding scatter ranks
  {
    ScatterToStriped(items, items, ranks);
  }
};
