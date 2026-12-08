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
 * BlockScanRaking provides variants of raking-based parallel prefix scan across a
 * thread block.
 */

#pragma once

#include "block_raking_layout.hpp"
#include "thread_scan.hpp"

/**
 * \brief BlockScanRaking provides variants of raking-based parallel prefix scan across
 * a thread block.
 */
template <typename T,      ///< Data type being scanned
          int BLOCK_DIM_X, ///< The thread block length in threads along the X dimension
          int BLOCK_DIM_Y, ///< The thread block length in threads along the Y dimension
          bool MEMOIZE>    ///< Whether or not to buffer outer raking scan partials to
                           ///< incur fewer shared memory reads at the expense of higher
                           ///< register pressure
struct BlockScanRaking {
  //---------------------------------------------------------------------
  // Types and constants
  //---------------------------------------------------------------------

  /// Constants
  enum {
    /// The thread block size in threads
    BLOCK_THREADS = BLOCK_DIM_X * BLOCK_DIM_Y,
  };

  /// Layout type for padded thread block raking grid
  typedef BlockRakingLayout<T, BLOCK_THREADS> BlockRakingLayout;

  /// Constants
  enum {
    /// Number of raking threads
    RAKING_THREADS = BlockRakingLayout::RAKING_THREADS,

    /// Number of raking elements per subgroup synchronous raking thread
    SEGMENT_LENGTH = BlockRakingLayout::SEGMENT_LENGTH,

    /// Cooperative work can be entirely subgroup synchronous
    SUBGROUP_SYNCHRONOUS = (int(BLOCK_THREADS) == int(RAKING_THREADS)),
  };

  ///  WarpScan utility type
  // typedef WarpScan<T, RAKING_THREADS> WarpScan;

  /// Shared memory storage layout type
  struct _TempStorage {
    typename BlockRakingLayout::TempStorage
        raking_grid;   ///< Padded thread block raking grid
    T block_aggregate; ///< Block aggregate
  };

  /// Alias wrapper allowing storage to be unioned
  struct TempStorage : Uninitialized<_TempStorage> {};

  //---------------------------------------------------------------------
  // Per-thread fields
  //---------------------------------------------------------------------

  // Thread fields
  _TempStorage& temp_storage;
  unsigned int linear_tid;
  T cached_segment[SEGMENT_LENGTH];
  sycl::nd_item<2> item_ct1;

  //---------------------------------------------------------------------
  // Utility methods
  //---------------------------------------------------------------------

  /// Templated reduction
  template <int ITERATION, typename ScanOp>
  PCL_ONEAPI_ALWAYS_INLINE T
  GuardedReduce(T* raking_ptr,    ///< [in] Input array
                ScanOp scan_op,   ///< [in] Binary reduction operator
                T raking_partial, ///< [in] Prefix to seed reduction with
                Int2Type<ITERATION> /*iteration*/)
  {
    if ((BlockRakingLayout::UNGUARDED) ||
        (((linear_tid * SEGMENT_LENGTH) + ITERATION) < BLOCK_THREADS)) {
      T addend = raking_ptr[ITERATION];
      raking_partial = scan_op(raking_partial, addend);
    }

    return GuardedReduce(
        raking_ptr, scan_op, raking_partial, Int2Type<ITERATION + 1>());
  }

  /// Templated reduction (base case)
  template <typename ScanOp>
  PCL_ONEAPI_ALWAYS_INLINE T
  GuardedReduce(T* /*raking_ptr*/,  ///< [in] Input array
                ScanOp /*scan_op*/, ///< [in] Binary reduction operator
                T raking_partial,   ///< [in] Prefix to seed reduction with
                Int2Type<SEGMENT_LENGTH> /*iteration*/)
  {
    return raking_partial;
  }

  /// Templated copy
  template <int ITERATION>
  PCL_ONEAPI_ALWAYS_INLINE void
  CopySegment(T* out, ///< [out] Out array
              T* in,  ///< [in] Input array
              Int2Type<ITERATION> /*iteration*/)
  {
    out[ITERATION] = in[ITERATION];
    CopySegment(out, in, Int2Type<ITERATION + 1>());
  }

  /// Templated copy (base case)
  PCL_ONEAPI_ALWAYS_INLINE void
  CopySegment(T* /*out*/, ///< [out] Out array
              T* /*in*/,  ///< [in] Input array
              Int2Type<SEGMENT_LENGTH> /*iteration*/)
  {}

  /// Performs upsweep raking reduction, returning the aggregate
  template <typename ScanOp>
  PCL_ONEAPI_ALWAYS_INLINE T
  Upsweep(ScanOp scan_op)
  {
    T* smem_raking_ptr =
        BlockRakingLayout::RakingPtr(temp_storage.raking_grid, linear_tid);

    // Read data into registers
    CopySegment(cached_segment, smem_raking_ptr, Int2Type<0>());

    T raking_partial = cached_segment[0];

    return GuardedReduce(cached_segment, scan_op, raking_partial, Int2Type<1>());
  }

  /// Performs exclusive downsweep raking scan
  template <typename ScanOp>
  PCL_ONEAPI_ALWAYS_INLINE void
  ExclusiveDownsweep(ScanOp scan_op, T raking_partial, bool apply_prefix = true)
  {
    T* smem_raking_ptr =
        BlockRakingLayout::RakingPtr(temp_storage.raking_grid, linear_tid);

    // Read data back into registers
    if (!MEMOIZE) {
      CopySegment(cached_segment, smem_raking_ptr, Int2Type<0>());
    }

    internal::ThreadScanExclusive(
        cached_segment, cached_segment, scan_op, raking_partial, apply_prefix);

    // Write data back to smem
    CopySegment(smem_raking_ptr, cached_segment, Int2Type<0>());
  }

  /// Performs inclusive downsweep raking scan
  template <typename ScanOp>
  PCL_ONEAPI_ALWAYS_INLINE void
  InclusiveDownsweep(ScanOp scan_op, T raking_partial, bool apply_prefix = true)
  {
    T* smem_raking_ptr =
        BlockRakingLayout::RakingPtr(temp_storage.raking_grid, linear_tid);

    // Read data back into registers
    if (!MEMOIZE) {
      CopySegment(cached_segment, smem_raking_ptr, Int2Type<0>());
    }

    internal::ThreadScanInclusive(
        cached_segment, cached_segment, scan_op, raking_partial, apply_prefix);

    // Write data back to smem
    CopySegment(smem_raking_ptr, cached_segment, Int2Type<0>());
  }

  //---------------------------------------------------------------------
  // Constructors
  //---------------------------------------------------------------------

  /// Constructor
  PCL_ONEAPI_ALWAYS_INLINE
  BlockScanRaking(TempStorage& temp_storage, sycl::nd_item<2> item_ct1)
  : temp_storage(temp_storage.Alias())
  , linear_tid(RowMajorTid(BLOCK_DIM_X, BLOCK_DIM_Y, item_ct1))
  , item_ct1(item_ct1)
  {}

  //---------------------------------------------------------------------
  // Exclusive scans
  //---------------------------------------------------------------------
  /// Computes an exclusive thread block-wide prefix scan using the specified binary \p
  /// scan_op functor.  Each thread contributes one input element.
  template <typename ScanOp>
  PCL_ONEAPI_ALWAYS_INLINE void
  ExclusiveScan(T input,                ///< [in] Calling thread's input items
                T& output,              ///< [out] Calling thread's output items (may be
                                        ///< aliased to \p input)
                const T& initial_value, ///< [in] Initial value to seed the
                                        ///< exclusive scan
                ScanOp scan_op)         ///< [in] Binary scan operator
  {
    if (SUBGROUP_SYNCHRONOUS) {
      // Short-circuit directly to subgroup-synchronous scan
      sycl::sub_group sg = item_ct1.get_sub_group();

      output = sycl::exclusive_scan_over_group(sg, input, initial_value, scan_op);
    }
    else {
      // Place thread partial into shared memory raking grid
      T* placement_ptr =
          BlockRakingLayout::PlacementPtr(temp_storage.raking_grid, linear_tid);
      *placement_ptr = input;

      CTA_SYNC(item_ct1);

      // Reduce parallelism down to just raking threads
      if (linear_tid < RAKING_THREADS) {
        // Raking upsweep reduction across shared partials
        T upsweep_partial = Upsweep(scan_op);

        // Exclusive Warp-synchronous scan
        T exclusive_partial;
        sycl::sub_group sg = item_ct1.get_sub_group();
        exclusive_partial = sycl::exclusive_scan_over_group(
            sg, upsweep_partial, initial_value, scan_op);

        // Exclusive raking downsweep scan
        ExclusiveDownsweep(scan_op, exclusive_partial);
      }

      CTA_SYNC(item_ct1);

      // Grab exclusive partial from shared memory
      output = *placement_ptr;
    }
  }

  /// Computes an exclusive thread block-wide prefix scan using the specified binary \p
  /// scan_op functor.  Each thread contributes one input element.  the call-back
  /// functor \p block_prefix_callback_op is invoked by the first subgroup in the block,
  /// and the value returned by <em>lane</em><sub>0</sub> in that subgroup is used as
  /// the "seed" value that logically prefixes the thread block's scan inputs.  Also
  /// provides every thread with the block-wide \p block_aggregate of all inputs.
  template <typename ScanOp,
            typename BlockPrefixCallbackOp>
  PCL_ONEAPI_ALWAYS_INLINE void
  ExclusiveScan(T input,   ///< [in] Calling thread's input item
                T& output, ///< [out] Calling thread's output item (may be aliased to \p
                           ///< input)
                ScanOp scan_op, ///< [in] Binary scan operator
                BlockPrefixCallbackOp& block_prefix_callback_op)
  ///< Call-back functor for specifying a thread block-wide
  ///< prefix to be applied to all inputs.
  {
    if (SUBGROUP_SYNCHRONOUS) {
      // Short-circuit directly to subgroup-synchronous scan
      T block_aggregate;
      sycl::sub_group sg = item_ct1.get_sub_group();
      output = sycl::exclusive_scan_over_group(sg, input, scan_op);

      block_aggregate = sycl::reduce_over_group(sg, input, scan_op);

      // Obtain subgroup-wide prefix in lane0, then broadcast to other lanes
      T block_prefix = block_prefix_callback_op(block_aggregate);

      output = scan_op(block_prefix, output);

      if (linear_tid == 0)
        output = block_prefix;
    }
    else {
      // Place thread partial into shared memory raking grid
      T* placement_ptr =
          BlockRakingLayout::PlacementPtr(temp_storage.raking_grid, linear_tid);
      *placement_ptr = input;

      CTA_SYNC(item_ct1);

      // Reduce parallelism down to just raking threads
      if (linear_tid < RAKING_THREADS) {
        sycl::sub_group sg = item_ct1.get_sub_group();

        // Raking upsweep reduction across shared partials
        T upsweep_partial = Upsweep(scan_op);

        // Warp-synchronous scan
        T exclusive_partial, block_aggregate;

        exclusive_partial =
            sycl::exclusive_scan_over_group(sg, upsweep_partial, scan_op);

        block_aggregate = sycl::reduce_over_group(sg, upsweep_partial, scan_op);

        // Obtain block-wide prefix in lane0, then broadcast to other lanes
        T block_prefix = block_prefix_callback_op(block_aggregate);

        // Update prefix with subgroup scan exclusive partial
        T downsweep_prefix = scan_op(block_prefix, exclusive_partial);
        if (linear_tid == 0)
          downsweep_prefix = block_prefix;

        // Exclusive raking downsweep scan
        ExclusiveDownsweep(scan_op, downsweep_prefix);
      }

      CTA_SYNC(item_ct1);

      // Grab thread prefix from shared memory
      output = *placement_ptr;
    }
  }
};
