/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2010-2012, Willow Garage, Inc.
 *  Copyright (c) 2014-, Open Perception, Inc.
 *
 *  All rights reserved.
 *
 *  Redistribution and use in source and binary forms, with or without
 *  modification, are permitted provided that the following conditions
 *  are met:
 *
 *   * Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 *   * Redistributions in binary form must reproduce the above
 *     copyright notice, this list of conditions and the following
 *     disclaimer in the documentation and/or other materials provided
 *     with the distribution.
 *   * Neither the name of the copyright holder(s) nor the names of its
 *     contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 *  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *  "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 *  FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *  COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 *  INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 *  BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 *  LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *  CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 *  LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 *  ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *  POSSIBILITY OF SUCH DAMAGE.
 *
 */

#include <oneapi/dpl/algorithm>
#include <oneapi/dpl/execution>
#include <oneapi/dpl/iterator>
#include <oneapi/dpl/numeric>


#include <pcl/oneapi/utils/segmented_sort.h>
#include <pcl/test/gtest.h>
#include <random>
#include <chrono>

using namespace pcl::oneapi;

constexpr int ITERATIONS = 10;
constexpr int SPEED_UP = 9;

inline double getTimeStamp()
{
  namespace sc = std::chrono;
  sc::system_clock::duration d = sc::system_clock::now().time_since_epoch();
  sc::seconds s = sc::duration_cast<sc::seconds>(d);
  return s.count() + (sc::duration_cast<sc::microseconds>(d - s).count()) / 1e6;
}


template <typename KeyT>
struct ReversedIota
{
  KeyT *data {};
  const int *offsets {};

  ReversedIota(KeyT *data,
               const int *offsets)
    : data(data)
    , offsets(offsets)
  {}

  void operator()(int segment_id) const
  {
    const int segment_begin = offsets[segment_id];
    const int segment_end = offsets[segment_id + 1];
    const int segment_size = segment_end - segment_begin;

    int count = 0;
    for (int i = segment_begin; i < segment_end; i++)
    {
      data[i] = static_cast<KeyT>(segment_size - 1 - count++);
    }
  }
};


template <typename KeyT>
struct Iota
{
  KeyT *data{};
  const int *offsets{};

  Iota(KeyT *data, const int *offsets)
      : data(data)
      , offsets(offsets)
  {}

  void operator()(int segment_id) const
  {
    const int segment_begin = offsets[segment_id];
    const int segment_end   = offsets[segment_id + 1];

    int count = 0;
    for (int i = segment_begin; i < segment_end; i++)
    {
      data[i] = static_cast<KeyT>(count++);
    }
  }
};


template <typename KeyT,
          typename ValueT>
class Input
{
  std::random_device rd_;
  std::mt19937 rng_;

  bool reverse {};
  int num_items {};

  std::vector<int> h_offsets;
  std::vector<KeyT> h_keys;
  std::vector<ValueT> h_values;

  pcl::oneapi::DeviceArray<int> d_offsets;
  pcl::oneapi::DeviceArray<KeyT> d_keys;
  pcl::oneapi::DeviceArray<ValueT> d_values;

public:
  Input(const std::vector<int> &h_segment_sizes)
    : num_items(static_cast<int>(
          std::reduce(h_segment_sizes.begin(), h_segment_sizes.end())))
    , h_offsets (h_segment_sizes.size() + 1)
    , h_keys (num_items)
    , h_values (num_items)
    , d_offsets (DeviceArray<int>(h_segment_sizes.size() + 1))
    , d_keys (DeviceArray<KeyT>(num_items))
    , d_values (DeviceArray<ValueT>(num_items))
  {
    update(h_segment_sizes);
  }

  ~Input()
  {
  }

  int get_num_items() const
  {
    return num_items;
  }

  int get_num_segments() const
  {
    return static_cast<unsigned int>(h_offsets.size() - 1);
  }

  KeyT *get_d_keys() const
  {
    return d_keys.ptr();
  }

  pcl::oneapi::DeviceArray<KeyT>& get_d_keys_vec()
  {
    return d_keys;
  }

  pcl::oneapi::DeviceArray<ValueT>& get_d_values_vec()
  {
    return d_values;
  }

  const pcl::oneapi::DeviceArray<int>& get_d_offsets_vec() const
  {
    return d_offsets;
  }

  const std::vector<int>& get_h_offsets()
  {
    return h_offsets;
  }

  ValueT *get_d_values()
  {
    return d_values.ptr();
  }


private:
  void update(const std::vector<int> &h_segment_sizes)
  {
    std::copy(h_segment_sizes.begin(), h_segment_sizes.end(), h_offsets.begin());
    fill_offsets();
    gen_keys();
  }

  void fill_offsets()
  {
    std::exclusive_scan(h_offsets.begin(), h_offsets.end(), h_offsets.begin(), 0);
    std::copy(h_offsets.begin(), h_offsets.end(), d_offsets.ptr());
  }

  void gen_keys()
  {
    KeyT *keys_output = h_keys.data();
    ValueT *values_output = h_values.data();
    const int *offsets = h_offsets.data();

    if (reverse)
    {
      Iota<KeyT> generator{keys_output, offsets};
      Iota<ValueT> generator2{values_output, offsets};

      for (int i = 0; i < get_num_segments(); i++)
      {
        generator(i);
        generator2(i);
      }
    }
    else
    {
      ReversedIota<KeyT> generator{keys_output, offsets};
      ReversedIota<ValueT> generator2{values_output, offsets};

      for (int i = 0; i < get_num_segments(); i++)
      {
        generator(i);
        generator2(i);
      }
    }
  }
};


template <typename KeyT,
          typename ValueT>
void HostReferenceSort(unsigned int num_segments,
                       std::vector<KeyT> &h_keys,
                       std::vector<ValueT> &h_values,
                       const std::vector<int> &h_offsets)
{
  for (unsigned int segment_i = 0; segment_i < num_segments; segment_i++)
  {
    const int segment_begin = h_offsets[segment_i];
    const int segment_size = h_offsets[segment_i + 1] - segment_begin;

    auto zipped_begin = ::oneapi::dpl::make_zip_iterator(h_keys.begin() + segment_begin,
                    h_values.begin() + segment_begin);

    std::stable_sort(zipped_begin, zipped_begin + segment_size,
        [](auto lhs, auto rhs) { return std::get<0>(lhs) < std::get<0>(rhs); });
  }
}

template <typename T>
T RandomValue(unsigned int max, std::mt19937 &rng)
{
  if (std::is_same<T, int>::value)
  {
    std::uniform_int_distribution<> dist(0, max);
    return dist(rng);
  }
  else if (std::is_same<T, float>::value)
  {
    std::uniform_real_distribution<> dist(0, max);
    return (T)dist(rng);
  }
}


template <typename KeyT,
          typename ValueT>
void RandomizeInput(std::vector<KeyT> &h_keys,
                    std::vector<ValueT> &h_values,
                    std::mt19937 &rng)
{

  int random_max_key;

  if (std::is_same<KeyT, int>::value)
  {
    random_max_key = (std::numeric_limits<KeyT>::max)();
  }
  else if (std::is_same<KeyT, float>::value)
  {
    random_max_key = 10000.0f;
  }

  for (std::size_t i = 0; i < h_keys.size(); i++)
  {
    h_keys[i] = RandomValue<KeyT>(random_max_key, rng);
    h_values[i] = RandomValue<ValueT>((std::numeric_limits<ValueT>::max)(), rng);
  }
}

template <typename KeyT,
          typename ValueT>
void Compare(const std::vector<KeyT> &h_keys,
             const std::vector<ValueT> &h_values,
             const std::vector<int> h_offsets,
             KeyT *d_keys,
             ValueT *d_values,
             unsigned int num_segments)
{
  for (unsigned int segment_i = 0; segment_i < num_segments; segment_i++)
  {
    const int segment_begin = h_offsets[segment_i];
    const int segment_size = h_offsets[segment_i + 1] - segment_begin;

    for (int item = 0; item < segment_size; item++)
    {
      // Check results
      EXPECT_EQ(h_keys[segment_begin + item], d_keys[segment_begin + item]);
      EXPECT_EQ(h_values[segment_begin + item], d_values[segment_begin + item]);
    }
  }
}

template <typename KeyT, typename ValueT>
void InputTestRandom(Input<KeyT, ValueT> &input, std::mt19937 &rng)
{
  std::vector<KeyT> h_keys(input.get_num_items());
  std::vector<ValueT> h_values(input.get_num_items());
  const std::vector<int> &h_offsets = input.get_h_offsets();

  pcl::oneapi::DeviceArray<KeyT> oneapi_keys_sorted(input.get_num_items());
  pcl::oneapi::DeviceArray<ValueT> oneapi_values_sorted(input.get_num_items());
  pcl::oneapi::DeviceArray<KeyT> oneapi_keys_unsorted = input.get_d_keys_vec();
  pcl::oneapi::DeviceArray<ValueT> oneapi_values_unsorted = input.get_d_values_vec();
  pcl::oneapi::DeviceArray<int> device_offsets = input.get_d_offsets_vec();

  RandomizeInput(h_keys, h_values, rng);

  oneapi_keys_unsorted.upload(h_keys);
  oneapi_values_unsorted.upload(h_values);

  std::cout << "Test segmented sort for num_items=" << input.get_num_items() << " num_segment=" <<
    input.get_num_segments() << "\n";

  // Warm up
  SegmentedSortPairs(oneapi_keys_unsorted,
                     oneapi_values_unsorted,
                     oneapi_keys_sorted,
                     oneapi_values_sorted,
                     device_offsets,
                     input.get_num_items(),
                     input.get_num_segments());

  auto gpu_start = getTimeStamp();
  for (int loop = 0; loop < ITERATIONS; loop++)
  {
    SegmentedSortPairs(oneapi_keys_unsorted,
                     oneapi_values_unsorted,
                     oneapi_keys_sorted,
                     oneapi_values_sorted,
                     device_offsets,
                     input.get_num_items(),
                     input.get_num_segments());
  }
  auto gpu_end = getTimeStamp();
  double gpu_time_taken = (gpu_end - gpu_start) / ITERATIONS * 1000.0;

  std::cout << "OneAPI time for segmented sort=" << gpu_time_taken << " milliseconds\n";

  // Can't loop for CPU as the keys already sorted after first loop.
  auto cpu_start = getTimeStamp();
  HostReferenceSort(input.get_num_segments(), h_keys, h_values, h_offsets);
  auto cpu_end = getTimeStamp();
  double cpu_time_taken = (cpu_end - cpu_start) * 1000.0;

  std::cout << "CPU time for segmented sort=" << cpu_time_taken << " milliseconds\n";

  EXPECT_GE(cpu_time_taken/gpu_time_taken, SPEED_UP);

  // Check sorted result
  Compare(h_keys, h_values, h_offsets, oneapi_keys_sorted.ptr(), oneapi_values_sorted.ptr(), input.get_num_segments());
}

template <
  typename KeyT,
  typename ValueT>
Input<KeyT, ValueT> GenRandomInput(unsigned int max_items,
                                   unsigned int min_segments,
                                   unsigned int max_segments,
                                   std::mt19937 &rng)
{
  int items_generated {};
  const int segments_num = 500;

  std::vector<int> segment_sizes;

  const int max_items_per_segment = 30000;

  for (int segment_id = 0; segment_id < segments_num; segment_id++)
  {
    const int segment_size_raw = RandomValue<int>(max_items_per_segment, rng);
    const int segment_size = segment_size_raw > 0 ? segment_size_raw : 0;

    if (segment_size + items_generated > max_items)
    {
      break;
    }

    items_generated += segment_size;
    segment_sizes.push_back(segment_size);
  }

  return Input<KeyT, ValueT>{segment_sizes};
}

template <typename KeyT, typename ValueT>
void TestSort(size_t min_segments, size_t max_segments)
{
  const size_t max_items = 7000000;
  std::random_device rd;
  std::mt19937 rng(rd());

  Input<KeyT, ValueT> random_input = GenRandomInput<KeyT, ValueT>(max_items,
                                                                  min_segments,
                                                                  max_segments,
                                                                  rng);

  InputTestRandom(random_input, rng);
}


template <typename KeyT, typename ValueT>
void TestSort()
{
  TestSort<KeyT, ValueT>(1 << 3, 1 << 12);
}


//////////////////////////////////////////////////////////////////////////////////////////////////////////////////
TEST(oneapi_sort, SegmentedSort)
{
  TestSort<float, float>();
  TestSort<int, float>();
  TestSort<float, int>();
}


int main (int argc, char** argv)
{
  // Run test
  testing::InitGoogleTest (&argc, argv);
  return (RUN_ALL_TESTS ());
}

