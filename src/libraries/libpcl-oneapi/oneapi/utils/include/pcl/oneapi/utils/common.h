/*
 * Software License Agreement (BSD License)
 *
 *  Copyright (c) 2011, Willow Garage, Inc.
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
 *   * Neither the name of Willow Garage, Inc. nor the names of its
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

#ifndef __PCL_ONEAPI_COMMON_H__
#define __PCL_ONEAPI_COMMON_H__

#include <sycl/sycl.hpp>

#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#ifndef __device_inline__
#define __device_inline__ __inline__ __attribute__((always_inline))
#endif

#define BUSY_WAIT_ITERATIONS 16
#define HIGH_LOAD_MAGNITUDE 10

/* Time in term of microseconds */
static double minimal_sleep_precision = 0.0;
static unsigned int high_load = 0;
static bool busy_wait = true;
static char passive_policy[] = "PASSIVE";

namespace pcl {
namespace oneapi {
template <typename T1, typename T2>
static inline T1
divUp(const T1 total, const T2 grain)
{
  return (total + grain - 1) / grain;
}

template <typename T1, typename T2>
static inline T1
align(const T1 total, const T2 grain)
{
  return divUp(total, grain) * grain;
}

static void
wait_for(sycl::event& event, size_t sleep_time = 1)
{
  using namespace std;
  using namespace std::chrono;

  if (!minimal_sleep_precision) {
    auto start = high_resolution_clock::now();
    std::this_thread::sleep_for(microseconds(1));
    auto end = high_resolution_clock::now();

    /* Measure minimal granularity of sleep time for the system */
    minimal_sleep_precision = (end - start).count() / 1e3;

    const char* wait_policy = std::getenv("PCL_ONEAPI_WAIT_POLICY");

    const int passive_name_len = sizeof(passive_policy);

    if (wait_policy && (sizeof(wait_policy) == passive_name_len) &&
        (std::strncmp(wait_policy, passive_policy, passive_name_len) == 0))
      busy_wait = false;
  }

  while (event.get_info<sycl::info::event::command_execution_status>() ==
         sycl::info::event_command_status::running) {

    if (busy_wait || high_load > 0) {
      continue;
    }
    else {
      auto start = high_resolution_clock::now();
      std::this_thread::sleep_for(microseconds(sleep_time));
      auto end = high_resolution_clock::now();

      double observed_sleep = (end - start).count() / 1e3;
      if (observed_sleep / (sleep_time + minimal_sleep_precision) >
          HIGH_LOAD_MAGNITUDE) {
        high_load = BUSY_WAIT_ITERATIONS;
      }
    }
  }
  if (high_load > 0)
    high_load--;
}

static void
wait_for(std::vector<sycl::event>& event_list, size_t sleep_time = 1)
{
  for (auto& event : event_list) {
    wait_for(event, sleep_time);
  }
}
} // namespace oneapi

namespace device {
using pcl::oneapi::divUp;
}
} // namespace pcl

#endif /* __PCL_ONEAPI_COMMON_H__ */
