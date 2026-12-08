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
 * The BlockRadixSort class provides [<em>collective</em>](index.html#sec0) methods for
 * radix sorting of items partitioned across a thread block.
 */

#pragma once

#include "block_exchange.hpp"
#include "block_radix_rank.hpp"
#include "util_type.hpp"

/**
 * \brief The BlockRadixSort class provides [<em>collective</em>](index.html#sec0)
 * methods for sorting items partitioned across a thread block using a radix sorting
 * method.  ![](sorting_logo.png)
 * \ingroup BlockModule
 *
 * \tparam KeyT                 KeyT type
 * \tparam BLOCK_DIM_X          The thread block length in threads along the X dimension
 * \tparam ITEMS_PER_THREAD     The number of items per thread
 * \tparam ValueT               <b>[optional]</b> ValueT type (default: NullType, which
 * indicates a keys-only sort)
 * \tparam RADIX_BITS           <b>[optional]</b> The number of radix bits per digit
 * place (default: 4 bits)
 * \tparam MEMOIZE_OUTER_SCAN   <b>[optional]</b> Whether or not to buffer outer raking
 * scan partials to incur fewer shared memory reads at the expense of higher register
 * pressure (default: true for architectures SM35 and newer, false otherwise).
 * \tparam INNER_SCAN_ALGORITHM <b>[optional]</b> The BlockScanAlgorithm algorithm to
 * use (default: BLOCK_SCAN_SUBGROUP_SCANS)
 * \tparam BLOCK_DIM_Y          <b>[optional]</b> The thread block length in threads
 * along the Y dimension (default: 1)
 *
 * \par Overview
 * The [<em>radix sorting method</em>](http://en.wikipedia.org/wiki/Radix_sort) arranges
 * items into ascending order.  It relies upon a positional representation for
 * keys, i.e., each key is comprised of an ordered sequence of symbols (e.g., digits,
 * characters, etc.) specified from least-significant to most-significant.  For a
 * given input sequence of keys and a set of rules specifying a total ordering
 * of the symbolic alphabet, the radix sorting method produces a lexicographic
 * ordering of those keys.
 *
 * \rowmajor
 *
 * \par Supported Types
 * BlockRadixSort can sort all of the built-in C++ numeric primitive types
 * (<tt>unsigned char</tt>, \p int, \p float, etc.)
 *
 * \par Floating-Point Special Cases
 *
 * - Positive and negative zeros are considered equivalent, and will be treated
 *   as such in the output.
 * - No special handling is implemented for NaN values; these are sorted
 *   according to their bit representations after any transformations.
 *
 * \par Bitwise Key Transformations
 * Although the direct radix sorting method can only be applied to unsigned
 * integral types, BlockRadixSort is able to sort signed and floating-point
 * types via simple bit-wise transformations that ensure lexicographic key
 * ordering.
 *
 * These transformations must be considered when restricting the
 * `[begin_bit, end_bit)` range, as the bitwise transformations will occur
 * before the bit-range truncation.
 *
 * Any transformations applied to the keys prior to sorting are reversed
 * while writing to the final output buffer.
 *
 * \par Type Specific Bitwise Transformations
 * To convert the input values into a radix-sortable bitwise representation,
 * the following transformations take place prior to sorting:
 *
 * - For unsigned integral values, the keys are used directly.
 * - For signed integral values, the sign bit is inverted.
 * - For positive floating point values, the sign bit is inverted.
 * - For negative floating point values, the full key is inverted.
 *
 * \par No Descending Sort Transformations
 * Unlike `DeviceRadixSort`, `BlockRadixSort` does not invert the input key bits
 * when performing a descending sort. Instead, it has special logic to reverse
 * the order of the keys while sorting.
 *
 * \par Stability
 * BlockRadixSort is stable. For floating-point types -0.0 and +0.0
 * are considered equal and appear in the result in the same order as they
 * appear in the input.
 *
 *
 * \par Performance Considerations
 * - \granularity
 *
 */
template <typename KeyT,
          int BLOCK_DIM_X,
          int ITEMS_PER_THREAD,
          typename ValueT,
          int RADIX_BITS = 4,
          int LOG_SUBGROUP = 4,
          bool MEMOIZE_OUTER_SCAN = true,
          BlockScanAlgorithm INNER_SCAN_ALGORITHM = BLOCK_SCAN_SUBGROUP_SCANS,
          int BLOCK_DIM_Y = 1>
class BlockRadixSort {
private:
  /******************************************************************************
   * Constants and type definitions
   ******************************************************************************/

  enum {
    // The thread block size in threads
    BLOCK_THREADS = BLOCK_DIM_X * BLOCK_DIM_Y,
  };

  // KeyT traits and unsigned bits type
  typedef Traits<KeyT> KeyTraits;
  typedef typename KeyTraits::UnsignedBits UnsignedBits;

  using BlockRadixSortT = BlockRadixSort<KeyT,
                                         BLOCK_DIM_X,
                                         ITEMS_PER_THREAD,
                                         ValueT,
                                         RADIX_BITS,
                                         LOG_SUBGROUP,
                                         MEMOIZE_OUTER_SCAN,
                                         INNER_SCAN_ALGORITHM>;

  /// Ascending BlockRadixRank utility type
  typedef BlockRadixRank<BLOCK_DIM_X,
                         RADIX_BITS,
                         false,
                         LOG_SUBGROUP,
                         MEMOIZE_OUTER_SCAN,
                         INNER_SCAN_ALGORITHM,
                         BLOCK_DIM_Y>
      AscendingBlockRadixRank;

  /// Descending BlockRadixRank utility type
  typedef BlockRadixRank<BLOCK_DIM_X,
                         RADIX_BITS,
                         true,
                         LOG_SUBGROUP,
                         MEMOIZE_OUTER_SCAN,
                         INNER_SCAN_ALGORITHM,
                         BLOCK_DIM_Y>
      DescendingBlockRadixRank;

  /// Digit extractor type
  typedef BFEDigitExtractor<KeyT> DigitExtractorT;

  /// BlockExchange utility type for keys
  typedef BlockExchange<KeyT,
                        BLOCK_DIM_X,
                        ITEMS_PER_THREAD,
                        LOG_SUBGROUP,
                        false,
                        BLOCK_DIM_Y>
      BlockExchangeKeys;

  /// BlockExchange utility type for values
  typedef BlockExchange<ValueT,
                        BLOCK_DIM_X,
                        ITEMS_PER_THREAD,
                        LOG_SUBGROUP,
                        false,
                        BLOCK_DIM_Y>
      BlockExchangeValues;

  /// Shared memory storage layout type
  union _TempStorage {
    typename AscendingBlockRadixRank::TempStorage asending_ranking_storage;
    typename DescendingBlockRadixRank::TempStorage descending_ranking_storage;
    typename BlockExchangeKeys::TempStorage exchange_keys;
    typename BlockExchangeValues::TempStorage exchange_values;
  };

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

  /// Rank keys (specialized for ascending sort)
  PCL_ONEAPI_ALWAYS_INLINE void
  RankKeys(UnsignedBits (&unsigned_keys)[ITEMS_PER_THREAD],
           int (&ranks)[ITEMS_PER_THREAD],
           DigitExtractorT digit_extractor,
           Int2Type<false> /*is_descending*/)
  {
    AscendingBlockRadixRank(temp_storage.asending_ranking_storage, item_ct1)
        .RankKeys(unsigned_keys, ranks, digit_extractor);
  }

  /// Rank keys (specialized for descending sort)
  PCL_ONEAPI_ALWAYS_INLINE void
  RankKeys(UnsignedBits (&unsigned_keys)[ITEMS_PER_THREAD],
           int (&ranks)[ITEMS_PER_THREAD],
           DigitExtractorT digit_extractor,
           Int2Type<true> /*is_descending*/)
  {
    DescendingBlockRadixRank(temp_storage.descending_ranking_storage, item_ct1)
        .RankKeys(unsigned_keys, ranks, digit_extractor);
  }

  /// ExchangeValues (specialized for key-value sort, to-blocked arrangement)
  PCL_ONEAPI_ALWAYS_INLINE void
  ExchangeValues(ValueT (&values)[ITEMS_PER_THREAD],
                 int (&ranks)[ITEMS_PER_THREAD],
                 Int2Type<true> /*is_blocked*/)
  {
    CTA_SYNC(item_ct1);

    // Exchange values through shared memory in blocked arrangement
    BlockExchangeValues(temp_storage.exchange_values, item_ct1)
        .ScatterToBlocked(values, ranks);
  }

  PCL_ONEAPI_ALWAYS_INLINE void
  ExchangeValues(ValueT (&values)[ITEMS_PER_THREAD],
                 int (&ranks)[ITEMS_PER_THREAD],
                 Int2Type<false> /*is_blocked*/)
  {
    CTA_SYNC(item_ct1);

    // Exchange values through shared memory in blocked arrangement
    BlockExchangeValues(temp_storage.exchange_values, item_ct1)
        .ScatterToStriped(values, ranks);
  }

  /// ExchangeValues (specialized for keys-only sort)
  template <int IS_BLOCKED>
  PCL_ONEAPI_ALWAYS_INLINE void
  ExchangeValues(ValueT (& /*values*/)[ITEMS_PER_THREAD],
                 int (& /*ranks*/)[ITEMS_PER_THREAD],
                 Int2Type<IS_BLOCKED> /*is_blocked*/)
  {}

  /// Sort blocked arrangement
  template <int DESCENDING>
  PCL_ONEAPI_ALWAYS_INLINE void
  SortBlocked(
      KeyT (&keys)[ITEMS_PER_THREAD],     ///< Keys to sort
      ValueT (&values)[ITEMS_PER_THREAD], ///< Values to sort
      int begin_bit, ///< The beginning (least-significant) bit index
                     ///< needed for key comparison
      int end_bit,   ///< The past-the-end (most-significant) bit index
                     ///< needed for key comparison
      Int2Type<DESCENDING> is_descending) ///< Tag whether is a descending-order sort
                                          ///< Tag whether is keys-only sort
  {
    UnsignedBits(&unsigned_keys)[ITEMS_PER_THREAD] =
        reinterpret_cast<UnsignedBits(&)[ITEMS_PER_THREAD]>(keys);

#pragma unroll
    for (int KEY = 0; KEY < ITEMS_PER_THREAD; KEY++) {
      unsigned_keys[KEY] = KeyTraits::TwiddleIn(unsigned_keys[KEY]);
    }

    // Radix sorting passes
    while (true) {
      int pass_bits = ONEAPI_MIN(RADIX_BITS, end_bit - begin_bit);
      DigitExtractorT digit_extractor(begin_bit, pass_bits);

      // Rank the blocked keys
      int ranks[ITEMS_PER_THREAD];
      RankKeys(unsigned_keys, ranks, digit_extractor, is_descending);
      begin_bit += RADIX_BITS;

      CTA_SYNC(item_ct1);

      // Exchange keys through shared memory in blocked arrangement
      BlockExchangeKeys(temp_storage.exchange_keys, item_ct1)
          .ScatterToBlocked(keys, ranks);

      // Exchange values through shared memory in blocked arrangement
      ExchangeValues(values, ranks, Int2Type<true>(), item_ct1);

      // Quit if done
      if (begin_bit >= end_bit)
        break;

      CTA_SYNC(item_ct1);
    }

// Untwiddle bits if necessary
#pragma unroll
    for (int KEY = 0; KEY < ITEMS_PER_THREAD; KEY++) {
      unsigned_keys[KEY] = KeyTraits::TwiddleOut(unsigned_keys[KEY]);
    }
  }

  /// Sort blocked -> striped arrangement
  template <int DESCENDING>
  PCL_ONEAPI_ALWAYS_INLINE void
  SortBlockedToStriped(
      KeyT (&keys)[ITEMS_PER_THREAD],     ///< Keys to sort
      ValueT (&values)[ITEMS_PER_THREAD], ///< Values to sort
      int begin_bit, ///< The beginning (least-significant) bit index needed
                     ///< for key comparison
      int end_bit,   ///< The past-the-end (most-significant) bit index needed
                     ///< for key comparison
      Int2Type<DESCENDING> is_descending) ///< Tag whether is a descending-order sort
  {
    UnsignedBits(&unsigned_keys)[ITEMS_PER_THREAD] =
        reinterpret_cast<UnsignedBits(&)[ITEMS_PER_THREAD]>(keys);

// Twiddle bits if necessary
#pragma unroll
    for (int KEY = 0; KEY < ITEMS_PER_THREAD; KEY++) {
      unsigned_keys[KEY] = KeyTraits::TwiddleIn(unsigned_keys[KEY]);
    }

    // Radix sorting passes
    while (true) {
      int pass_bits = ONEAPI_MIN(RADIX_BITS, end_bit - begin_bit);
      DigitExtractorT digit_extractor(begin_bit, pass_bits);

      // Rank the blocked keys
      int ranks[ITEMS_PER_THREAD];
      RankKeys(unsigned_keys, ranks, digit_extractor, is_descending);
      begin_bit += RADIX_BITS;

      CTA_SYNC(item_ct1);

      // Check if this is the last pass
      if (begin_bit >= end_bit) {
        // Last pass exchanges keys through shared memory in striped arrangement
        BlockExchangeKeys(temp_storage.exchange_keys, item_ct1)
            .ScatterToStriped(keys, ranks);

        // Last pass exchanges through shared memory in striped arrangement
        ExchangeValues(values, ranks, Int2Type<false>());

        // Quit
        break;
      }

      // Exchange keys through shared memory in blocked arrangement
      BlockExchangeKeys(temp_storage.exchange_keys, item_ct1)
          .ScatterToBlocked(keys, ranks);

      // Exchange values through shared memory in blocked arrangement
      ExchangeValues(values, ranks, Int2Type<true>());

      CTA_SYNC(item_ct1);
    }

// Untwiddle bits if necessary
#pragma unroll
    for (int KEY = 0; KEY < ITEMS_PER_THREAD; KEY++) {
      unsigned_keys[KEY] = KeyTraits::TwiddleOut(unsigned_keys[KEY]);
    }
  }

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
  BlockRadixSort(TempStorage& temp_storage,
                 sycl::nd_item<2> item_ct1) ///< [in] Reference to memory allocation
                                            ///< having layout type TempStorage
  : temp_storage(temp_storage.Alias())
  , linear_tid(RowMajorTid(BLOCK_DIM_X, BLOCK_DIM_Y, item_ct1))
  , item_ct1(item_ct1)
  {}

  //@}  end member group
  /******************************************************************/ /**
                                                                        * \name Sorting
                                                                        * (blocked
                                                                        * arrangements)
                                                                        *********************************************************************/
  //@{

  /**
   * \brief Performs an ascending block-wide radix sort across a [<em>blocked
   * arrangement</em>](index.html#sec5sec3) of keys and values.
   *
   * \par
   * - BlockRadixSort can only accommodate one associated tile of values. To "truck
   * along" more than one tile of values, simply perform a key-value sort of the keys
   * paired with a temporary value array that enumerates the key indices.  The reordered
   * indices can then be used as a gather-vector for exchanging other associated tile
   * data through shared memory.
   *
   */
  PCL_ONEAPI_ALWAYS_INLINE void
  Sort(KeyT (&keys)[ITEMS_PER_THREAD],     ///< [in-out] Keys to sort
       ValueT (&values)[ITEMS_PER_THREAD], ///< [in-out] Values to sort
       int begin_bit = 0, ///< [in] <b>[optional]</b> The beginning (least-significant)
                          ///< bit index needed for key comparison
       int end_bit = sizeof(KeyT) *
                     8) ///< [in] <b>[optional]</b> The past-the-end (most-significant)
                        ///< bit index needed for key comparison
  {
    SortBlocked(keys, values, begin_bit, end_bit, Int2Type<false>());
  }

  /**
   * \brief Performs a descending block-wide radix sort across a [<em>blocked
   * arrangement</em>](index.html#sec5sec3) of keys and values.
   *
   * \par
   * - BlockRadixSort can only accommodate one associated tile of values. To "truck
   * along" more than one tile of values, simply perform a key-value sort of the keys
   * paired with a temporary value array that enumerates the key indices.  The reordered
   * indices can then be used as a gather-vector for exchanging other associated tile
   * data through shared memory.
   *
   */
  PCL_ONEAPI_ALWAYS_INLINE void
  SortDescending(
      KeyT (&keys)[ITEMS_PER_THREAD],     ///< [in-out] Keys to sort
      ValueT (&values)[ITEMS_PER_THREAD], ///< [in-out] Values to sort
      int begin_bit = 0, ///< [in] <b>[optional]</b> The beginning (least-significant)
                         ///< bit index needed for key comparison
      int end_bit = sizeof(KeyT) *
                    8) ///< [in] <b>[optional]</b> The past-the-end (most-significant)
                       ///< bit index needed for key comparison
  {
    SortBlocked(keys, values, begin_bit, end_bit, Int2Type<true>());
  }

  /**
   * \brief Performs an ascending radix sort across a [<em>blocked
   * arrangement</em>](index.html#sec5sec3) of keys and values, leaving them in a
   * [<em>striped arrangement</em>](index.html#sec5sec3).
   *
   * \par
   * - BlockRadixSort can only accommodate one associated tile of values. To "truck
   * along" more than one tile of values, simply perform a key-value sort of the keys
   * paired with a temporary value array that enumerates the key indices.  The reordered
   * indices can then be used as a gather-vector for exchanging other associated tile
   * data through shared memory.
   *
   */
  PCL_ONEAPI_ALWAYS_INLINE void
  SortBlockedToStriped(
      KeyT (&keys)[ITEMS_PER_THREAD],     ///< [in-out] Keys to sort
      ValueT (&values)[ITEMS_PER_THREAD], ///< [in-out] Values to sort
      int begin_bit = 0, ///< [in] <b>[optional]</b> The beginning (least-significant)
                         ///< bit index needed for key comparison
      int end_bit = sizeof(KeyT) *
                    8) ///< [in] <b>[optional]</b> The past-the-end (most-significant)
                       ///< bit index needed for key comparison
  {
    SortBlockedToStriped(keys, values, begin_bit, end_bit, Int2Type<false>());
  }

  //@}  end member group
};

/**
 * \example example_block_radix_sort.cu
 */
