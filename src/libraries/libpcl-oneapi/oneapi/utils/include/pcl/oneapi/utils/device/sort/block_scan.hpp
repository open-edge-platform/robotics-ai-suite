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
 * The BlockScan class provides [<em>collective</em>](index.html#sec0) methods for
 * computing a parallel prefix sum/scan of items partitioned across a thread block.
 */

#pragma once

#include "block_scan_raking.hpp"
#include "thread_reduce.hpp"
#include "util_type.hpp"

/******************************************************************************
 * Algorithmic variants
 ******************************************************************************/

/**
 * \brief BlockScanAlgorithm enumerates alternative algorithms for BlockScan to compute
 * a parallel prefix scan across a thread block.
 */
enum BlockScanAlgorithm {

  /**
   * \par Overview
   * An efficient "raking reduce-then-scan" prefix scan algorithm.  Execution is
   * comprised of five phases:
   * -# Upsweep sequential reduction in registers (if threads contribute more than one
   * input each).  Each thread then places the partial reduction of its item(s) into
   * shared memory.
   * -# Upsweep sequential reduction in shared memory.  Threads within a single warp
   * rake across segments of shared partial reductions.
   * -# A warp-synchronous Kogge-Stone style exclusive scan within the raking warp.
   * -# Downsweep sequential exclusive scan in shared memory.  Threads within a single
   * warp rake across segments of shared partial reductions, seeded with the warp-scan
   * output.
   * -# Downsweep sequential scan in registers (if threads contribute more than one
   * input), seeded with the raking scan output.
   *
   * \par
   * \image html block_scan_raking.png
   * <div class="centercaption">\p BLOCK_SCAN_RAKING data flow for a hypothetical
   * 16-thread thread block and 4-thread raking warp.</div>
   *
   * \par Performance Considerations
   * - Although this variant may suffer longer turnaround latencies when the
   *   GPU is under-occupied, it can often provide higher overall throughput
   *   across the GPU when suitably occupied.
   */
  BLOCK_SCAN_RAKING,

  /**
   * \par Overview
   * Similar to BLOCK_SCAN_RAKING, but with fewer shared memory reads at
   * the expense of higher register pressure.  Raking threads preserve their
   * "upsweep" segment of values in registers while performing warp-synchronous
   * scan, allowing the "downsweep" not to re-read them from shared memory.
   */
  BLOCK_SCAN_RAKING_MEMOIZE,

  /**
   * \par Overview
   * A quick "tiled warpscans" prefix scan algorithm.  Execution is comprised of four
   * phases:
   * -# Upsweep sequential reduction in registers (if threads contribute more than one
   * input each).  Each thread then places the partial reduction of its item(s) into
   * shared memory.
   * -# Compute a shallow, but inefficient warp-synchronous Kogge-Stone style scan
   * within each warp.
   * -# A propagation phase where the warp scan outputs in each warp are updated with
   * the aggregate from each preceding warp.
   * -# Downsweep sequential scan in registers (if threads contribute more than one
   * input), seeded with the raking scan output.
   *
   * \par
   * \image html block_scan_warpscans.png
   * <div class="centercaption">\p BLOCK_SCAN_SUBGROUP_SCANS data flow for a
   * hypothetical 16-thread thread block and 4-thread raking warp.</div>
   *
   * \par Performance Considerations
   * - Although this variant may suffer lower overall throughput across the
   *   GPU because due to a heavy reliance on inefficient warpscans, it can
   *   often provide lower turnaround latencies when the GPU is under-occupied.
   */
  BLOCK_SCAN_SUBGROUP_SCANS,
};

/******************************************************************************
 * Block scan
 ******************************************************************************/

/**
 * \brief The BlockScan class provides [<em>collective</em>](index.html#sec0) methods
 * for computing a parallel prefix sum/scan of items partitioned across a thread block.
 * ![](block_scan_logo.png)
 * \ingroup BlockModule
 *
 * \tparam T                Data type being scanned
 * \tparam BLOCK_DIM_X      The thread block length in threads along the X dimension
 * \tparam ALGORITHM        <b>[optional]</b> BlockScanAlgorithm enumerator specifying
 * the underlying algorithm to use (default: BLOCK_SCAN_RAKING)
 * \tparam BLOCK_DIM_Y      <b>[optional]</b> The thread block length in threads along
 * the Y dimension (default: 1)
 *
 * \par Overview
 * - Given a list of input elements and a binary reduction operator, a [<em>prefix
 * scan</em>](http://en.wikipedia.org/wiki/Prefix_sum) produces an output list where
 * each element is computed to be the reduction of the elements occurring earlier in the
 * input list.  <em>Prefix sum</em> connotes a prefix scan with the addition operator.
 * The term \em inclusive indicates that the <em>i</em><sup>th</sup> output reduction
 * incorporates the <em>i</em><sup>th</sup> input. The term \em exclusive indicates the
 * <em>i</em><sup>th</sup> input is not incorporated into the <em>i</em><sup>th</sup>
 * output reduction.
 * - \rowmajor
 * - BlockScan can be optionally specialized by algorithm to accommodate different
 * workload profiles:
 *   -# <b>BLOCK_SCAN_RAKING</b>.  An efficient (high throughput) "raking
 * reduce-then-scan" prefix scan algorithm. [More...](\ref BlockScanAlgorithm)
 *   -# <b>BLOCK_SCAN_RAKING_MEMOIZE</b>.  Similar to BLOCK_SCAN_RAKING, but having
 * higher throughput at the expense of additional register pressure for intermediate
 * storage. [More...](\ref BlockScanAlgorithm)
 *   -# <b>BLOCK_SCAN_SUBGROUP_SCANS</b>.  A quick (low latency) "tiled warpscans"
 * prefix scan algorithm. [More...](\ref BlockScanAlgorithm)
 *
 * \par Performance Considerations
 * - \granularity
 * - Uses special instructions when applicable (e.g., warp \p SHFL)
 * - Uses synchronization-free communication between warp lanes when applicable
 * - Invokes a minimal number of minimal block-wide synchronization barriers (only
 *   one or two depending on algorithm selection)
 * - Incurs zero bank conflicts for most types
 * - Computation is slightly more efficient (i.e., having lower instruction overhead)
 * for:
 *   - Prefix sum variants (<b><em>vs.</em></b> generic scan)
 *   - \blocksize
 * - See BlockScanAlgorithm for performance details regarding algorithmic alternatives
 */
template <typename T,
          int BLOCK_DIM_X,
          BlockScanAlgorithm ALGORITHM = BLOCK_SCAN_RAKING,
          int BLOCK_DIM_Y = 1>
class BlockScan {
private:
  /******************************************************************************
   * Constants and type definitions
   ******************************************************************************/

  /// Constants
  enum {
    /// The thread block size in threads
    BLOCK_THREADS = BLOCK_DIM_X * BLOCK_DIM_Y,
  };

  /**
   * Ensure the template parameterization meets the requirements of the
   * specified algorithm. Currently, the BLOCK_SCAN_SUBGROUP_SCANS policy
   * cannot be used with thread block sizes not a multiple of the
   * architectural warp size.
   */
  static const BlockScanAlgorithm SAFE_ALGORITHM =
      ((ALGORITHM == BLOCK_SCAN_SUBGROUP_SCANS) && (BLOCK_THREADS % 16 != 0))
          ? BLOCK_SCAN_RAKING
          : ALGORITHM;

  //    typedef BlockScanWarpScans<T, BLOCK_DIM_X, BLOCK_DIM_Y, BLOCK_DIM_Z> WarpScans;
  typedef BlockScanRaking<T,
                          BLOCK_DIM_X,
                          BLOCK_DIM_Y,
                          (SAFE_ALGORITHM == BLOCK_SCAN_RAKING_MEMOIZE)>
      Raking;

  /// Define the delegate type for the desired algorithm
  //    using InternalBlockScan =
  //      cub::detail::conditional_t<
  //        SAFE_ALGORITHM == BLOCK_SCAN_SUBGROUP_SCANS, WarpScans, Raking>;
  using InternalBlockScan = Raking;

  /// Shared memory storage layout type for BlockScan
  typedef typename InternalBlockScan::TempStorage _TempStorage;

  /******************************************************************************
   * Thread fields
   ******************************************************************************/

  /// Shared storage reference
  _TempStorage& temp_storage;

  /// Linear thread-id
  unsigned int linear_tid;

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

  /******************************************************************************
   * Public types
   ******************************************************************************/
public:
  /// \smemstorage{BlockScan}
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
  BlockScan(TempStorage& temp_storage,
            sycl::nd_item<2> item_ct1) ///< [in] Reference to memory allocation
                                       ///< having layout type TempStorage
  : temp_storage(temp_storage.Alias())
  , linear_tid(RowMajorTid(BLOCK_DIM_X, BLOCK_DIM_Y, item_ct1))
  , item_ct1(item_ct1)
  {}

  //@}  end member group
  /******************************************************************/ /**
                                                                        * \name
                                                                        * Exclusive
                                                                        * prefix sum
                                                                        * operations
                                                                        *********************************************************************/
  //@{

  /**
   * \brief Computes an exclusive block-wide prefix scan using addition (+) as the scan
   * operator.  Each thread contributes one input element.  The value of 0 is applied as
   * the initial value, and is assigned to \p output in <em>thread</em><sub>0</sub>.
   *
   */
  template <int ITEMS_PER_THREAD>
  PCL_ONEAPI_ALWAYS_INLINE void
  ExclusiveSum(T (&input)[ITEMS_PER_THREAD],  ///< [in] Calling thread's input item
               T (&output)[ITEMS_PER_THREAD]) ///< [out] Calling thread's output item
                                              ///< (may be aliased to \p input)
  {
    T initial_value{};

    ExclusiveScan(input, output, initial_value, sycl::plus<>());
  }

  /**
   * \brief Computes an exclusive block-wide prefix scan using addition (+) as the scan
   * operator.  Each thread contributes one input element.  Instead of using 0 as the
   * block-wide prefix, the call-back functor \p block_prefix_callback_op is invoked by
   * the first warp in the block, and the value returned by <em>lane</em><sub>0</sub> in
   * that warp is used as the "seed" value that logically prefixes the thread block's
   * scan inputs.  Also provides every thread with the block-wide \p block_aggregate of
   * all inputs.
   *
   * \par
   * - \identityzero
   * - The \p block_prefix_callback_op functor must implement a member function <tt>T
   * operator()(T block_aggregate)</tt>. The functor's input parameter \p
   * block_aggregate is the same value also returned by the scan operation. The functor
   * will be invoked by the first warp of threads in the block, however only the return
   * value from lane is applied as the block-wide prefix.  Can be stateful.
   */
  template <typename BlockPrefixCallbackOp>
  PCL_ONEAPI_ALWAYS_INLINE void
  ExclusiveSum(T input,   ///< [in] Calling thread's input item
               T& output, ///< [out] Calling thread's output item (may be
                          ///< aliased to \p input)
               BlockPrefixCallbackOp&
                   block_prefix_callback_op) ///< [in-out]
                                             ///< <b>[<em>warp</em><sub>0</sub>
                                             ///< only]</b> Call-back functor
                                             ///< for specifying a block-wide
                                             ///< prefix to be applied to the
                                             ///< logical input sequence.
  {
    ExclusiveScan(input, output, sycl::plus<>(), block_prefix_callback_op);
  }

  /**
   * \brief Computes an exclusive block-wide prefix scan using addition (+) as the scan
   * operator.  Each thread contributes an array of consecutive input elements.  Instead
   * of using 0 as the block-wide prefix, the call-back functor \p
   * block_prefix_callback_op is invoked by the first warp in the block, and the value
   * returned by <em>lane</em><sub>0</sub> in that warp is used as the "seed" value that
   * logically prefixes the thread block's scan inputs.  Also provides every thread with
   * the block-wide \p block_aggregate of all inputs.
   *
   * \par
   * - \identityzero
   * - The \p block_prefix_callback_op functor must implement a member function <tt>T
   * operator()(T block_aggregate)</tt>. The functor's input parameter \p
   * block_aggregate is the same value also returned by the scan operation. The functor
   * will be invoked by the first warp of threads in the block, however only the return
   * value from <em>lane</em><sub>0</sub> is applied as the block-wide prefix.  Can be
   * stateful.
   * - \blocked
   * - \granularity
   */
  template <int ITEMS_PER_THREAD,
            typename BlockPrefixCallbackOp>
  PCL_ONEAPI_ALWAYS_INLINE void
  ExclusiveSum(T (&input)[ITEMS_PER_THREAD],  ///< [in] Calling thread's input items
               T (&output)[ITEMS_PER_THREAD], ///< [out] Calling thread's output items
                                              ///< (may be aliased to \p input)
               BlockPrefixCallbackOp&
                   block_prefix_callback_op) ///< [in-out]
                                             ///< <b>[<em>warp</em><sub>0</sub>
                                             ///< only]</b> Call-back functor for
                                             ///< specifying a block-wide prefix to be
                                             ///< applied to the logical input
                                             ///< sequence.
  {
    ExclusiveScan(input, output, sycl::plus<>(), block_prefix_callback_op);
  }

  /**
   * \brief Computes an exclusive block-wide prefix scan using the specified binary \p
   * scan_op functor.  Each thread contributes one input element.
   *
   */
  template <typename ScanOp>
  PCL_ONEAPI_ALWAYS_INLINE void
  ExclusiveScan(T input,         ///< [in] Calling thread's input item
                T& output,       ///< [out] Calling thread's output item (may be
                                 ///< aliased to \p input)
                T initial_value, ///< [in] Initial value to seed the exclusive
                                 ///< scan (and is assigned to \p output[0] in
                                 ///< <em>thread</em><sub>0</sub>)
                ScanOp scan_op)  ///< [in] Binary scan functor
  {
    InternalBlockScan(temp_storage, item_ct1)
        .ExclusiveScan(input, output, initial_value, scan_op);
  }
  /**
   * \brief Computes an exclusive block-wide prefix scan using the specified binary \p
   * scan_op functor.  Each thread contributes one input element.
   *
   */
  template <int ITEMS_PER_THREAD, typename ScanOp>
  PCL_ONEAPI_ALWAYS_INLINE void
  ExclusiveScan(T (&input)[ITEMS_PER_THREAD],  ///< [in] Calling thread's input item
                T (&output)[ITEMS_PER_THREAD], ///< [out] Calling thread's output item
                                               ///< (may be aliased to \p input)
                T initial_value, ///< [in] Initial value to seed the exclusive
                                 ///< scan (and is assigned to \p output[0] in
                                 ///< <em>thread</em><sub>0</sub>)
                ScanOp scan_op)  ///< [in] Binary scan functor
  {

    // Reduce consecutive thread items in registers
    T thread_prefix = internal::ThreadReduce(input, scan_op);

    // Exclusive thread block-scan
    ExclusiveScan(thread_prefix, thread_prefix, initial_value, scan_op);

    // Exclusive scan in registers with prefix as seed
    internal::ThreadScanExclusive(input, output, scan_op, thread_prefix);
  }

  /**
   * \brief Computes an exclusive block-wide prefix scan using the specified binary \p
   * scan_op functor.  Each thread contributes one input element.  the call-back functor
   * \p block_prefix_callback_op is invoked by the first warp in the block, and the
   * value returned by <em>lane</em><sub>0</sub> in that warp is used as the "seed"
   * value that logically prefixes the thread block's scan inputs.  Also provides every
   * thread with the block-wide \p block_aggregate of all inputs.
   *
   * \par
   * - The \p block_prefix_callback_op functor must implement a member function <tt>T
   * operator()(T block_aggregate)</tt>. The functor's input parameter \p
   * block_aggregate is the same value also returned by the scan operation. The functor
   * will be invoked by the first warp of threads in the block, however only the return
   * value from <em>lane</em><sub>0</sub> is applied as the block-wide prefix.  Can be
   * stateful.
   * - Supports non-commutative scan operators.
   */
  template <typename ScanOp, typename BlockPrefixCallbackOp>
  PCL_ONEAPI_ALWAYS_INLINE void
  ExclusiveScan(T input,        ///< [in] Calling thread's input item
                T& output,      ///< [out] Calling thread's output item (may be
                                ///< aliased to \p input)
                ScanOp scan_op, ///< [in] Binary scan functor
                BlockPrefixCallbackOp&
                    block_prefix_callback_op) ///< [in-out]
                                              ///< <b>[<em>warp</em><sub>0</sub>
                                              ///< only]</b> Call-back functor
                                              ///< for specifying a block-wide
                                              ///< prefix to be applied to the
                                              ///< logical input sequence.
  {
    InternalBlockScan(temp_storage, item_ct1)
        .ExclusiveScan(input, output, scan_op, block_prefix_callback_op);
  }
};
