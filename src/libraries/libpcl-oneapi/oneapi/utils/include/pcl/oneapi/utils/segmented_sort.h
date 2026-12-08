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

#ifndef __PCL_ONEAPI_SEGMENTED_SORT_H__
#define __PCL_ONEAPI_SEGMENTED_SORT_H__

#ifdef _WIN32
#define ONEDPL_USE_PREDEFINED_POLICIES 0
#endif

#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/utils/common.h>
#include <pcl/oneapi/utils/device/sort/agent_segmented_radix_sort.hpp>
#include <pcl/oneapi/utils/double_buffer.hpp>

#include <oneapi/dpl/iterator>
#include <tbb/tbb.h>

namespace pcl {
namespace oneapi {

template <typename KeyT, typename ValueT>
struct DeviceSegmentedSortPolicy {
  using DominantT =
      typename std::conditional<(sizeof(ValueT) > sizeof(KeyT)), ValueT, KeyT>::type;

  constexpr static int BLOCK_THREADS = 128;
  constexpr static int RADIX_BITS = 4;
  constexpr static int ITEMS_PER_THREAD = 4;
  constexpr static int LOG_SUBGROUP = 4;

  using LargeSegmentPolicy = AgentRadixSortDownsweepPolicy<BLOCK_THREADS,
                                                           ITEMS_PER_THREAD,
                                                           LOG_SUBGROUP,
                                                           DominantT,
                                                           BLOCK_LOAD_DIRECT,
                                                           RADIX_RANK_MATCH,
                                                           BLOCK_SCAN_SUBGROUP_SCANS,
                                                           RADIX_BITS>;
};

template <typename KeyT, typename ValueT, typename OffsetT, typename SegmentPolicyT>
void
DeviceSegmentedSortKernel(
    const KeyT* d_keys_in_orig,
    KeyT* d_keys_out_orig,
    device_double_buffer<KeyT> d_keys_double_buffer,
    const ValueT* d_values_in_orig,
    ValueT* d_values_out_orig,
    device_double_buffer<ValueT> d_values_double_buffer,
    const OffsetT* d_begin_offsets,
    const OffsetT* d_end_offsets,
    sycl::nd_item<2>& item_ct1,
    typename AgentSegmentedRadixSort<false, SegmentPolicyT, KeyT, ValueT, int>::
        TempStorage* temp_storage_ct1)
{
  const unsigned int segment_id = item_ct1.get_group_linear_id();

  OffsetT segment_begin = d_begin_offsets[segment_id];
  OffsetT segment_end = d_end_offsets[segment_id];
  OffsetT num_items = segment_end - segment_begin;

  if (num_items <= 0) {
    return;
  }

  using AgentSegmentedRadixSortT =
      AgentSegmentedRadixSort<false, SegmentPolicyT, KeyT, ValueT, int>;

  union type_ct3 {
    typename AgentSegmentedRadixSortT::TempStorage block_sort;
  };

  type_ct3* temp_storage = (type_ct3*)temp_storage_ct1;

  AgentSegmentedRadixSortT agent(num_items, temp_storage->block_sort, item_ct1);

  constexpr int cacheable_tile_size =
      SegmentPolicyT::BLOCK_THREADS * SegmentPolicyT::ITEMS_PER_THREAD;

  d_keys_in_orig += segment_begin;
  d_keys_out_orig += segment_begin;

  d_values_in_orig += segment_begin;
  d_values_out_orig += segment_begin;

  constexpr int begin_bit = 0;
  constexpr int end_bit = sizeof(KeyT) * 8;

  if (num_items <= cacheable_tile_size) {
    agent.ProcessSinglePass(begin_bit,
                            end_bit,
                            d_keys_in_orig,
                            d_values_in_orig,
                            d_keys_out_orig,
                            d_values_out_orig);
  }
  else {
    int current_bit = begin_bit;

    int pass_bits = ONEAPI_MIN(SegmentPolicyT::RADIX_BITS, (end_bit - current_bit));

    d_keys_double_buffer =
        device_double_buffer<KeyT>(d_keys_double_buffer.current() + segment_begin,
                                   d_keys_double_buffer.alternate() + segment_begin);

    d_values_double_buffer = device_double_buffer<ValueT>(
        d_values_double_buffer.current() + segment_begin,
        d_values_double_buffer.alternate() + segment_begin);

    agent.ProcessIterative(current_bit,
                           pass_bits,
                           d_keys_in_orig,
                           d_values_in_orig,
                           d_keys_double_buffer.current(),
                           d_values_double_buffer.current());

    current_bit += pass_bits;

#pragma unroll 1
    while (current_bit < end_bit) {
      int pass_bits = ONEAPI_MIN(SegmentPolicyT::RADIX_BITS, (end_bit - current_bit));

      CTA_SYNC(item_ct1);

      agent.ProcessIterative(current_bit,
                             pass_bits,
                             d_keys_double_buffer.current(),
                             d_values_double_buffer.current(),
                             d_keys_double_buffer.alternate(),
                             d_values_double_buffer.alternate());

      d_keys_double_buffer.swap();
      d_values_double_buffer.swap();
      current_bit += pass_bits;
    }
  }
}

template <typename KeyT, typename ValueT>
void
SyclSegmentedSortPairs(sycl::queue& q,
                       DeviceArray<KeyT>& input_keys,
                       DeviceArray<ValueT>& input_values,
                       DeviceArray<KeyT>& output_keys,
                       DeviceArray<ValueT>& output_values,
                       const int* d_offsets,
                       int num_items,
                       int num_segments)
{
  if (!((input_keys.size() > 0) && (input_values.size() > 0) &&
        (d_offsets != nullptr) && (num_items > 0) && (num_segments > 0))) {
    std::cerr << "Invalid input for segmented sort" << std::endl;
    return;
  }

  using LargeSegmentPolicyT =
      typename DeviceSegmentedSortPolicy<KeyT, ValueT>::LargeSegmentPolicy;

  constexpr int BLOCK_THREADS = LargeSegmentPolicyT::BLOCK_THREADS;
  constexpr int SUBGROUP_THREADS = LargeSegmentPolicyT::SUBGROUP_THREADS;

  DoubleBuffer<KeyT> d_keys(const_cast<KeyT*>(input_keys.ptr()), output_keys.ptr());
  DoubleBuffer<ValueT> d_values(const_cast<ValueT*>(input_values.ptr()),
                                output_values.ptr());

  using AgentSegmentedRadixSortT =
      AgentSegmentedRadixSort<false, LargeSegmentPolicyT, KeyT, ValueT, int>;

  int align_num_items = pcl::oneapi::align(num_segments * BLOCK_THREADS, BLOCK_THREADS);

  KeyT* d_keys_temp = sycl::malloc_shared<KeyT>(num_items, q);
  ValueT* d_values_temp = sycl::malloc_shared<ValueT>(num_items, q);

  sycl::range<2> global(1, align_num_items);
  sycl::range<2> local(1, BLOCK_THREADS);

  q.submit([&](sycl::handler& cgh) {
     sycl::local_accessor<typename AgentSegmentedRadixSortT::TempStorage, 0>
         temp_storage_ct1(cgh);

     cgh.parallel_for(
         sycl::nd_range<2>(global, local),
         [=](sycl::nd_item<2> item_ct1) [[sycl::reqd_sub_group_size(
             SUBGROUP_THREADS)]] {
           device_double_buffer<KeyT> d_keys_double_buffer(d_keys_temp,
                                                           d_keys.Alternate());
           device_double_buffer<ValueT> d_values_double_buffer(d_values_temp,
                                                               d_values.Alternate());

           DeviceSegmentedSortKernel<KeyT, ValueT, int, LargeSegmentPolicyT>(
               d_keys.Current(),
               GetFinalOutput(d_keys),
               d_keys_double_buffer,
               d_values.Current(),
               GetFinalOutput(d_values),
               d_values_double_buffer,
               d_offsets,
               d_offsets + 1,
               item_ct1,
               temp_storage_ct1.template get_multi_ptr<sycl::access::decorated::no>()
                   .get());
         });
   }).wait();

  free(d_keys_temp, q);
  free(d_values_temp, q);
}

template <typename KeyT, typename ValueT>
void
SegmentedSortPairs(DeviceArray<KeyT>& input_keys,
                   DeviceArray<ValueT>& input_values,
                   DeviceArray<KeyT>& output_keys,
                   DeviceArray<ValueT>& output_values,
                   const int* d_offsets,
                   int num_items,
                   int num_segments)
{
  SegmentedSortPairs(getDefaultQueue(),
                     input_keys,
                     input_values,
                     output_keys,
                     output_values,
                     d_offsets,
                     num_items,
                     num_segments);
}

template <typename KeyT, typename ValueT>
void
SegmentedSortPairs(sycl::queue& q,
                   DeviceArray<KeyT>& input_keys,
                   DeviceArray<ValueT>& input_values,
                   DeviceArray<KeyT>& output_keys,
                   DeviceArray<ValueT>& output_values,
                   const int* d_offsets,
                   int num_items,
                   int num_segments)
{
  if (q.get_device().is_gpu()) {
    SyclSegmentedSortPairs(q,
                           input_keys,
                           input_values,
                           output_keys,
                           output_values,
                           d_offsets,
                           num_items,
                           num_segments);
  }
  else {
    tbb::parallel_for(
        tbb::blocked_range<size_t>(0, num_segments),
        [&](const tbb::blocked_range<size_t>& range) {
          for (int i = range.begin(); i < range.end(); i++) {
            const int32_t queries_start_idx = d_offsets[i];
            const size_t num_queries_i = d_offsets[i + 1] - d_offsets[i];

            auto input_begin = ::oneapi::dpl::make_zip_iterator(
                input_keys + queries_start_idx, input_values + queries_start_idx);

            tbb::parallel_sort(
                input_begin, input_begin + num_queries_i, [](auto lhs, auto rhs) {
                  return std::get<0>(lhs) < std::get<0>(rhs);
                });
          }
        });

    output_keys = input_keys;
    output_values = input_values;
  }
}

} // namespace oneapi
} // namespace pcl

#endif
