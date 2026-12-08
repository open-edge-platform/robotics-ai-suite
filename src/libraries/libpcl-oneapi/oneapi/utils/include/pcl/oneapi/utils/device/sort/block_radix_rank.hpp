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
 * BlockRadixRank provides operations for ranking unsigned integer types within a thread
 * block
 */

#pragma once

#include "block_scan.hpp"
#include "thread_reduce.hpp"
#include "util_type.hpp"

/**
 * \brief Radix ranking algorithm, the algorithm used to implement stable ranking of the
 * keys from a single tile. Note that different ranking algorithms require different
 * initial arrangements of keys to function properly.
 */
enum RadixRankAlgorithm {
  /** Ranking using the BlockRadixRank algorithm with MEMOIZE_OUTER_SCAN == false. It
   * uses thread-private histograms, and thus uses more shared memory. Requires blocked
   * arrangement of keys. Does not support count callbacks. */
  RADIX_RANK_BASIC,
  /** Ranking using the BlockRadixRank algorithm with MEMOIZE_OUTER_SCAN ==
   * true. Similar to RADIX_RANK BASIC, it requires blocked arrangement of
   * keys and does not support count callbacks.*/
  RADIX_RANK_MEMOIZE,
  /** Ranking using the BlockRadixRankMatch algorithm. It uses subgroup-private
   * histograms and matching for ranking the keys in a single item in subgroup.
   * Therefore, it uses less shared memory compared to RADIX_RANK_BASIC. It requires
   * subgroup-striped key arrangement and supports count callbacks. */
  RADIX_RANK_MATCH,
};

/** Empty callback implementation */
template <int BINS_PER_THREAD>
struct BlockRadixRankEmptyCallback {
  PCL_ONEAPI_ALWAYS_INLINE void
  operator()(int (&bins)[BINS_PER_THREAD])
  {
    (void)bins;
  }
};

/**
 * \brief BlockRadixRank provides operations for ranking unsigned integer types within a
 * thread block.
 * \ingroup BlockModule
 *
 * \tparam BLOCK_DIM_X          The thread block length in threads along the X dimension
 * \tparam RADIX_BITS           The number of radix bits per digit place
 * \tparam IS_DESCENDING           Whether or not the sorted-order is high-to-low
 * \tparam MEMOIZE_OUTER_SCAN   <b>[optional]</b> Whether or not to buffer outer raking
 * scan partials to incur fewer shared memory reads at the expense of higher register
 * pressure (default: true for architectures SM35 and newer, false otherwise).  See
 * BlockScanAlgorithm::BLOCK_SCAN_RAKING_MEMOIZE for more details.
 * \tparam INNER_SCAN_ALGORITHM <b>[optional]</b> The BlockScanAlgorithm algorithm to
 * use (default: BLOCK_SCAN_SUBGROUP_SCANS)
 * \tparam BLOCK_DIM_Y          <b>[optional]</b> The thread block length in threads
 * along the Y dimension (default: 1)
 *
 * \par Overview
 * Blah...
 * - Keys must be in a form suitable for radix ranking (i.e., unsigned bits).
 * - \blocked
 *
 */
template <int BLOCK_DIM_X,
          int RADIX_BITS,
          bool IS_DESCENDING,
          int LOG_SUBGROUP,
          bool MEMOIZE_OUTER_SCAN = true,
          BlockScanAlgorithm INNER_SCAN_ALGORITHM = BLOCK_SCAN_SUBGROUP_SCANS,
          int BLOCK_DIM_Y = 1>
class BlockRadixRank {
private:
  /******************************************************************************
   * Type definitions and constants
   ******************************************************************************/

  // Integer type for digit counters (to be packed into words of type PackedCounters)
  typedef unsigned short DigitCounter;

  // Integer type for packing DigitCounters into columns of shared memory banks
  using PackedCounter = unsigned int;

  enum {
    // The thread block size in threads
    BLOCK_THREADS = BLOCK_DIM_X * BLOCK_DIM_Y,

    RADIX_DIGITS = 1 << RADIX_BITS,

    LOG_SUBGROUP_THREADS = LOG_SUBGROUP,
    SUBGROUP_THREADS = 1 << LOG_SUBGROUP_THREADS,
    SUBGROUPS = (BLOCK_THREADS + SUBGROUP_THREADS - 1) / SUBGROUP_THREADS,

    BYTES_PER_COUNTER = sizeof(DigitCounter),
    LOG_BYTES_PER_COUNTER = Log2<BYTES_PER_COUNTER>::VALUE,

    PACKING_RATIO = static_cast<int>(sizeof(PackedCounter) / sizeof(DigitCounter)),
    LOG_PACKING_RATIO = Log2<PACKING_RATIO>::VALUE,

    LOG_COUNTER_LANES = ONEAPI_MAX((int(RADIX_BITS) - int(LOG_PACKING_RATIO)),
                                   0), // Always at least one lane
    COUNTER_LANES = 1 << LOG_COUNTER_LANES,

    // The number of packed counters per thread (plus one for padding)
    PADDED_COUNTER_LANES = COUNTER_LANES + 1,
    RAKING_SEGMENT = PADDED_COUNTER_LANES,
  };

public:
  enum {
    /// Number of bin-starting offsets tracked per thread
    BINS_TRACKED_PER_THREAD =
        ONEAPI_MAX(1, (RADIX_DIGITS + BLOCK_THREADS - 1) / BLOCK_THREADS),
  };

private:
  /// BlockScan type
  typedef BlockScan<PackedCounter, BLOCK_DIM_X, INNER_SCAN_ALGORITHM, BLOCK_DIM_Y>
      BlockScan;

  /// Shared memory storage layout type for BlockRadixRank
  struct PCL_ONEAPI_ALIGN(16) _TempStorage {
    union Aliasable {
      DigitCounter digit_counters[PADDED_COUNTER_LANES][BLOCK_THREADS][PACKING_RATIO];
      PackedCounter raking_grid[BLOCK_THREADS][RAKING_SEGMENT];

    } aliasable;

    // Storage for scanning local ranks
    typename BlockScan::TempStorage block_scan;
  };

  /******************************************************************************
   * Thread fields
   ******************************************************************************/

  /// Shared storage reference
  _TempStorage& temp_storage;

  /// Linear thread-id
  unsigned int linear_tid;

  /// Copy of raking segment, promoted to registers
  PackedCounter cached_segment[RAKING_SEGMENT];

  sycl::nd_item<2> item_ct1;

  /******************************************************************************
   * Utility methods
   ******************************************************************************/

  /**
   * Internal storage allocator
   */
  PCL_ONEAPI_ALWAYS_INLINE _TempStorage&
  PrivateStorage(_TempStorage* private_storage)
  {

    return (*private_storage);
  }

  /**
   * Performs upsweep raking reduction, returning the aggregate
   */
  PCL_ONEAPI_ALWAYS_INLINE PackedCounter
  Upsweep()
  {
    PackedCounter* smem_raking_ptr = temp_storage.aliasable.raking_grid[linear_tid];
    PackedCounter* raking_ptr;

    if (MEMOIZE_OUTER_SCAN) {
// Copy data into registers
#pragma unroll
      for (int i = 0; i < RAKING_SEGMENT; i++) {
        cached_segment[i] = smem_raking_ptr[i];
      }
      raking_ptr = cached_segment;
    }
    else {
      raking_ptr = smem_raking_ptr;
    }

    return internal::ThreadReduce<RAKING_SEGMENT>(raking_ptr, sycl::plus<>());
  }

  /// Performs exclusive downsweep raking scan
  PCL_ONEAPI_ALWAYS_INLINE void
  ExclusiveDownsweep(PackedCounter raking_partial)
  {
    PackedCounter* smem_raking_ptr = temp_storage.aliasable.raking_grid[linear_tid];

    PackedCounter* raking_ptr = (MEMOIZE_OUTER_SCAN) ? cached_segment : smem_raking_ptr;

    // Exclusive raking downsweep scan
    internal::ThreadScanExclusive<RAKING_SEGMENT>(
        raking_ptr, raking_ptr, sycl::plus<>(), raking_partial);

    if (MEMOIZE_OUTER_SCAN) {
// Copy data back to smem
#pragma unroll
      for (int i = 0; i < RAKING_SEGMENT; i++) {
        smem_raking_ptr[i] = cached_segment[i];
      }
    }
  }

  /**
   * Reset shared memory digit counters
   */
  PCL_ONEAPI_ALWAYS_INLINE void
  ResetCounters()
  {
// Reset shared memory digit counters
#pragma unroll
    for (int LANE = 0; LANE < PADDED_COUNTER_LANES; LANE++) {
      *((PackedCounter*)temp_storage.aliasable.digit_counters[LANE][linear_tid]) = 0;
    }
  }

  /**
   * Block-scan prefix callback
   */
  struct PrefixCallBack {
    PCL_ONEAPI_ALWAYS_INLINE PackedCounter
    operator()(PackedCounter block_aggregate)
    {
      PackedCounter block_prefix = 0;

// Propagate totals in packed fields
#pragma unroll
      for (int PACKED = 1; PACKED < PACKING_RATIO; PACKED++) {
        block_prefix += block_aggregate << (sizeof(DigitCounter) * 8 * PACKED);
      }

      return block_prefix;
    }
  };

  /**
   * Scan shared memory digit counters.
   */
  PCL_ONEAPI_ALWAYS_INLINE void
  ScanCounters()
  {
    // Upsweep scan
    PackedCounter raking_partial = Upsweep();

    // Compute exclusive sum
    PackedCounter exclusive_partial;
    PrefixCallBack prefix_call_back;
    BlockScan(temp_storage.block_scan, item_ct1)
        .ExclusiveSum(raking_partial, exclusive_partial, prefix_call_back);

    // Downsweep scan with exclusive partial
    ExclusiveDownsweep(exclusive_partial);
  }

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
   * \brief Collective constructor using a private static allocation of shared memory as
   * temporary storage.
   */
  PCL_ONEAPI_ALWAYS_INLINE
  BlockRadixRank(sycl::nd_item<2> item_ct1, _TempStorage* private_storage)
  : temp_storage(PrivateStorage(private_storage))
  , linear_tid(RowMajorTid(BLOCK_DIM_X, BLOCK_DIM_Y, item_ct1))
  {}

  /**
   * \abrief Collective constructor using the specified memory allocation as temporary
   * storage.
   */
  PCL_ONEAPI_ALWAYS_INLINE
  BlockRadixRank(TempStorage& temp_storage,
                 sycl::nd_item<2> item_ct1) ///< [in] Reference to memory allocation
                                            ///< having layout type TempStorage
  : temp_storage(temp_storage.Alias())
  , linear_tid(RowMajorTid(BLOCK_DIM_X, BLOCK_DIM_Y, item_ct1))
  , item_ct1(item_ct1)
  {}

  //@}  end member group
  /******************************************************************/ /**
                                                                        * \name Raking
                                                                        *********************************************************************/
  //@{

  /**
   * \brief Rank keys.
   */
  template <typename UnsignedBits,
            int KEYS_PER_THREAD,
            typename DigitExtractorT>
  PCL_ONEAPI_ALWAYS_INLINE void
  RankKeys(UnsignedBits (&keys)[KEYS_PER_THREAD], ///< [in] Keys for this tile
           int (&ranks)[KEYS_PER_THREAD],         ///< [out] For each key, the local
                                                  ///< rank within the tile
           DigitExtractorT digit_extractor)       ///< [in] The digit extractor
  {
    DigitCounter
        thread_prefixes[KEYS_PER_THREAD]; // For each key, the count of previous keys in
                                          // this tile having the same digit
    DigitCounter*
        digit_counters[KEYS_PER_THREAD]; // For each key, the byte-offset of its
                                         // corresponding digit counter in smem

    // Reset shared memory digit counters
    ResetCounters();

#pragma unroll
    for (int ITEM = 0; ITEM < KEYS_PER_THREAD; ++ITEM) {
      // Get digit
      unsigned int digit = digit_extractor.Digit(keys[ITEM]);

      // Get sub-counter
      unsigned int sub_counter = digit >> LOG_COUNTER_LANES;

      // Get counter lane
      unsigned int counter_lane = digit & (COUNTER_LANES - 1);

      if (IS_DESCENDING) {
        sub_counter = PACKING_RATIO - 1 - sub_counter;
        counter_lane = COUNTER_LANES - 1 - counter_lane;
      }

      // Pointer to smem digit counter
      digit_counters[ITEM] =
          &temp_storage.aliasable.digit_counters[counter_lane][linear_tid][sub_counter];

      // Load thread-exclusive prefix
      thread_prefixes[ITEM] = *digit_counters[ITEM];

      // Store inclusive prefix
      *digit_counters[ITEM] = thread_prefixes[ITEM] + 1;
    }

    CTA_SYNC(item_ct1);

    // Scan shared memory counters
    ScanCounters();

    CTA_SYNC(item_ct1);

// Extract the local ranks of each key
#pragma unroll
    for (int ITEM = 0; ITEM < KEYS_PER_THREAD; ++ITEM) {
      // Add in thread block exclusive prefix
      ranks[ITEM] = thread_prefixes[ITEM] + *digit_counters[ITEM];
    }
  }

  /**
   * \brief Rank keys.  For the lower \p RADIX_DIGITS threads, digit counts for each
   * digit are provided for the corresponding thread.
   */
  template <typename UnsignedBits,
            int KEYS_PER_THREAD,
            typename DigitExtractorT>
  PCL_ONEAPI_ALWAYS_INLINE void
  RankKeys(UnsignedBits (&keys)[KEYS_PER_THREAD], ///< [in] Keys for this tile
           int (&ranks)[KEYS_PER_THREAD],   ///< [out] For each key, the local rank
                                            ///< within the tile (out parameter)
           DigitExtractorT digit_extractor, ///< [in] The digit extractor
           int (&exclusive_digit_prefix)
               [BINS_TRACKED_PER_THREAD]) ///< [out] The exclusive prefix sum for
                                          ///< the digits [(threadIdx.x *
                                          ///< BINS_TRACKED_PER_THREAD) ...
                                          ///< (threadIdx.x *
                                          ///< BINS_TRACKED_PER_THREAD) +
                                          ///< BINS_TRACKED_PER_THREAD - 1]
  {
    // Rank keys
    RankKeys(keys, ranks, digit_extractor);

// Get the inclusive and exclusive digit totals corresponding to the calling thread.
#pragma unroll
    for (int track = 0; track < BINS_TRACKED_PER_THREAD; ++track) {
      int bin_idx = (linear_tid * BINS_TRACKED_PER_THREAD) + track;

      if ((BLOCK_THREADS == RADIX_DIGITS) || (bin_idx < RADIX_DIGITS)) {
        if (IS_DESCENDING)
          bin_idx = RADIX_DIGITS - bin_idx - 1;

        // Obtain ex/inclusive digit counts.  (Unfortunately these all reside in the
        // first counter column, resulting in unavoidable bank conflicts.)
        unsigned int counter_lane = (bin_idx & (COUNTER_LANES - 1));
        unsigned int sub_counter = bin_idx >> (LOG_COUNTER_LANES);

        exclusive_digit_prefix[track] =
            temp_storage.aliasable.digit_counters[counter_lane][0][sub_counter];
      }
    }
  }
};

/**
 * Radix-rank using match.any
 */
template <int BLOCK_DIM_X,
          int RADIX_BITS,
          bool IS_DESCENDING,
          int LOG_SUBGROUP,
          BlockScanAlgorithm INNER_SCAN_ALGORITHM = BLOCK_SCAN_SUBGROUP_SCANS,
          int BLOCK_DIM_Y = 1>
class BlockRadixRankMatch {
private:
  /******************************************************************************
   * Type definitions and constants
   ******************************************************************************/

  typedef int32_t RankT;
  typedef int32_t DigitCounterT;

  enum {
    // The thread block size in threads
    BLOCK_THREADS = BLOCK_DIM_X * BLOCK_DIM_Y,

    RADIX_DIGITS = 1 << RADIX_BITS,

    LOG_SUBGROUP_THREADS = LOG_SUBGROUP,
    SUBGROUP_THREADS = 1 << LOG_SUBGROUP_THREADS,
    SUBGROUPS = (BLOCK_THREADS + SUBGROUP_THREADS - 1) / SUBGROUP_THREADS,

    PADDED_SUBGROUPS = ((SUBGROUPS & 0x1) == 0) ? SUBGROUPS + 1 : SUBGROUPS,

    COUNTERS = PADDED_SUBGROUPS * RADIX_DIGITS,
    RAKING_SEGMENT = (COUNTERS + BLOCK_THREADS - 1) / BLOCK_THREADS,
    PADDED_RAKING_SEGMENT =
        ((RAKING_SEGMENT & 0x1) == 0) ? RAKING_SEGMENT + 1 : RAKING_SEGMENT,
  };

public:
  enum {
    /// Number of bin-starting offsets tracked per thread
    BINS_TRACKED_PER_THREAD =
        ONEAPI_MAX(1, (RADIX_DIGITS + BLOCK_THREADS - 1) / BLOCK_THREADS),
  };

private:
  /// BlockScan type
  typedef BlockScan<DigitCounterT, BLOCK_THREADS, INNER_SCAN_ALGORITHM, BLOCK_DIM_Y>
      BlockScanT;

  /// Shared memory storage layout type for BlockRadixRank
  struct PCL_ONEAPI_ALIGN(16) _TempStorage {
    typename BlockScanT::TempStorage block_scan;

    union PCL_ONEAPI_ALIGN(16) Aliasable {
      volatile DigitCounterT subgroup_digit_counters[RADIX_DIGITS][PADDED_SUBGROUPS];
      DigitCounterT raking_grid[BLOCK_THREADS][PADDED_RAKING_SEGMENT];

    } aliasable;
  };

  /******************************************************************************
   * Thread fields
   ******************************************************************************/

  /// Shared storage reference
  _TempStorage& temp_storage;

  /// Linear thread-id
  unsigned int linear_tid;

  sycl::nd_item<2> item_ct1;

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
  BlockRadixRankMatch(
      TempStorage& temp_storage,
      sycl::nd_item<2> item_ct1) ///< [in] Reference to memory allocation
                                 ///< having layout type TempStorage
  : temp_storage(temp_storage.Alias())
  , linear_tid(RowMajorTid(BLOCK_DIM_X, BLOCK_DIM_Y, item_ct1))
  , item_ct1(item_ct1)
  {}

  //@}  end member group
  /******************************************************************/ /**
                                                                        * \name Raking
                                                                        *********************************************************************/
  //@{

  /** \brief Computes the count of keys for each digit value, and calls the
   * callback with the array of key counts.

   * @tparam CountsCallback The callback type. It should implement an instance
   * overload of operator()(int (&bins)[BINS_TRACKED_PER_THREAD]), where bins
   * is an array of key counts for each digit value distributed in block
   * distribution among the threads of the thread block. Key counts can be
   * used, to update other data structures in global or shared
   * memory. Depending on the implementation of the ranking algoirhtm
   * (see BlockRadixRankMatchEarlyCounts), key counts may become available
   * early, therefore, they are returned through a callback rather than a
   * separate output parameter of RankKeys().
   */
  template <int KEYS_PER_THREAD, typename CountsCallback>
  PCL_ONEAPI_ALWAYS_INLINE void
  CallBack(CountsCallback callback)
  {
    int bins[BINS_TRACKED_PER_THREAD];
// Get count for each digit
#pragma unroll
    for (int track = 0; track < BINS_TRACKED_PER_THREAD; ++track) {
      int bin_idx = (linear_tid * BINS_TRACKED_PER_THREAD) + track;
      const int TILE_ITEMS = KEYS_PER_THREAD * BLOCK_THREADS;

      if ((BLOCK_THREADS == RADIX_DIGITS) || (bin_idx < RADIX_DIGITS)) {
        if (IS_DESCENDING) {
          bin_idx = RADIX_DIGITS - bin_idx - 1;
          bins[track] =
              (bin_idx > 0
                   ? temp_storage.aliasable.subgroup_digit_counters[bin_idx - 1][0]
                   : TILE_ITEMS) -
              temp_storage.aliasable.subgroup_digit_counters[bin_idx][0];
        }
        else {
          bins[track] =
              (bin_idx < RADIX_DIGITS - 1
                   ? temp_storage.aliasable.subgroup_digit_counters[bin_idx + 1][0]
                   : TILE_ITEMS) -
              temp_storage.aliasable.subgroup_digit_counters[bin_idx][0];
        }
      }
    }
    callback(bins);
  }

  /**
   * \brief Rank keys.
   */
  template <typename UnsignedBits,
            int KEYS_PER_THREAD,
            typename DigitExtractorT,
            typename CountsCallback>
  PCL_ONEAPI_ALWAYS_INLINE void
  RankKeys(UnsignedBits (&keys)[KEYS_PER_THREAD], ///< [in] Keys for this tile
           int (&ranks)[KEYS_PER_THREAD],         ///< [out] For each key, the local
                                                  ///< rank within the tile
           DigitExtractorT digit_extractor,       ///< [in] The digit extractor
           CountsCallback callback)
  {
    // Initialize shared digit counters

#pragma unroll
    for (int ITEM = 0; ITEM < PADDED_RAKING_SEGMENT; ++ITEM)
      temp_storage.aliasable.raking_grid[linear_tid][ITEM] = 0;

    CTA_SYNC(item_ct1);

    // Each subgroup will strip-mine its section of input, one strip at a time

    volatile DigitCounterT* digit_counters[KEYS_PER_THREAD];
    uint32_t subgroup_id = linear_tid >> LOG_SUBGROUP_THREADS;

    uint32_t lane_mask_lt = ~(~(1 << LaneId(item_ct1))) - 1;

#pragma unroll
    for (int ITEM = 0; ITEM < KEYS_PER_THREAD; ++ITEM) {
      // My digit
      uint32_t digit = digit_extractor.Digit(keys[ITEM]);

      if (IS_DESCENDING)
        digit = RADIX_DIGITS - digit - 1;

      uint32_t peer_mask = MatchAny(digit, SUBGROUP_THREADS, item_ct1);

      CTA_SYNC(item_ct1);

      // Pointer to smem digit counter for this key
      digit_counters[ITEM] =
          &temp_storage.aliasable.subgroup_digit_counters[digit][subgroup_id];

      // Number of occurrences in previous strips
      DigitCounterT subgroup_digit_prefix = *digit_counters[ITEM];

      // subgroup-barrier
      SUBGROUP_SYNC(item_ct1);

      // Number of peers having same digit as me
      int32_t digit_count = sycl::popcount(peer_mask);

      // Number of lower-ranked peers having same digit seen so far
      int32_t peer_digit_prefix = sycl::popcount(peer_mask & lane_mask_lt);

      if (peer_digit_prefix == 0) {
        // First thread for each digit updates the shared subgroup counter
        *digit_counters[ITEM] = DigitCounterT(subgroup_digit_prefix + digit_count);
      }

      // subgroup-barrier
      SUBGROUP_SYNC(item_ct1);

      // Number of prior keys having same digit
      ranks[ITEM] = subgroup_digit_prefix + DigitCounterT(peer_digit_prefix);
    }

    CTA_SYNC(item_ct1);

    // Scan subgroup counters

    DigitCounterT scan_counters[PADDED_RAKING_SEGMENT];

#pragma unroll
    for (int ITEM = 0; ITEM < PADDED_RAKING_SEGMENT; ++ITEM)
      scan_counters[ITEM] = temp_storage.aliasable.raking_grid[linear_tid][ITEM];

    BlockScanT(temp_storage.block_scan, item_ct1)
        .ExclusiveSum(scan_counters, scan_counters);

#pragma unroll
    for (int ITEM = 0; ITEM < PADDED_RAKING_SEGMENT; ++ITEM)
      temp_storage.aliasable.raking_grid[linear_tid][ITEM] = scan_counters[ITEM];

    CTA_SYNC(item_ct1);
    if (!std::is_same<CountsCallback,
                      BlockRadixRankEmptyCallback<BINS_TRACKED_PER_THREAD>>::value) {
      CallBack<KEYS_PER_THREAD>(callback);
    }

// Seed ranks with counter values from previous subgroups
#pragma unroll
    for (int ITEM = 0; ITEM < KEYS_PER_THREAD; ++ITEM)
      ranks[ITEM] += *digit_counters[ITEM];
  }

  template <typename UnsignedBits, int KEYS_PER_THREAD, typename DigitExtractorT>
  PCL_ONEAPI_ALWAYS_INLINE void
  RankKeys(UnsignedBits (&keys)[KEYS_PER_THREAD],
           int (&ranks)[KEYS_PER_THREAD],
           DigitExtractorT digit_extractor)
  {
    RankKeys(keys,
             ranks,
             digit_extractor,
             BlockRadixRankEmptyCallback<BINS_TRACKED_PER_THREAD>());
  }

  /**
   * \brief Rank keys.  For the lower \p RADIX_DIGITS threads, digit counts for each
   * digit are provided for the corresponding thread.
   */
  template <typename UnsignedBits,
            int KEYS_PER_THREAD,
            typename DigitExtractorT,
            typename CountsCallback>
  PCL_ONEAPI_ALWAYS_INLINE void
  RankKeys(UnsignedBits (&keys)[KEYS_PER_THREAD], ///< [in] Keys for this tile
           int (&ranks)[KEYS_PER_THREAD],   ///< [out] For each key, the local rank
                                            ///< within the tile (out parameter)
           DigitExtractorT digit_extractor, ///< [in] The digit extractor
           int (&exclusive_digit_prefix)
               [BINS_TRACKED_PER_THREAD], ///< [out] The exclusive prefix sum for
                                          ///< the digits [(threadIdx.x *
                                          ///< BINS_TRACKED_PER_THREAD) ...
                                          ///< (threadIdx.x *
                                          ///< BINS_TRACKED_PER_THREAD) +
                                          ///< BINS_TRACKED_PER_THREAD - 1]
           CountsCallback callback)
  {
    RankKeys(keys, ranks, digit_extractor, callback);

// Get exclusive count for each digit
#pragma unroll
    for (int track = 0; track < BINS_TRACKED_PER_THREAD; ++track) {
      int bin_idx = (linear_tid * BINS_TRACKED_PER_THREAD) + track;

      if ((BLOCK_THREADS == RADIX_DIGITS) || (bin_idx < RADIX_DIGITS)) {
        if (IS_DESCENDING)
          bin_idx = RADIX_DIGITS - bin_idx - 1;

        exclusive_digit_prefix[track] =
            temp_storage.aliasable.subgroup_digit_counters[bin_idx][0];
      }
    }
  }

  template <typename UnsignedBits,
            int KEYS_PER_THREAD,
            typename DigitExtractorT>
  PCL_ONEAPI_ALWAYS_INLINE void
  RankKeys(UnsignedBits (&keys)[KEYS_PER_THREAD], ///< [in] Keys for this tile
           int (&ranks)[KEYS_PER_THREAD], ///< [out] For each key, the local rank
                                          ///< within the tile (out parameter)
           DigitExtractorT digit_extractor,
           int (&exclusive_digit_prefix)
               [BINS_TRACKED_PER_THREAD]) ///< [out] The exclusive prefix sum for
                                          ///< the digits [(threadIdx.x *
                                          ///< BINS_TRACKED_PER_THREAD) ...
                                          ///< (threadIdx.x *
                                          ///< BINS_TRACKED_PER_THREAD) +
                                          ///< BINS_TRACKED_PER_THREAD - 1]
  {
    RankKeys(keys,
             ranks,
             digit_extractor,
             exclusive_digit_prefix,
             BlockRadixRankEmptyCallback<BINS_TRACKED_PER_THREAD>());
  }
};
