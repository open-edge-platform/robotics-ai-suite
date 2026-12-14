#pragma once

#include <sycl/sycl.hpp>

namespace pcl::oneapi {

inline sycl::queue&
getDefaultQueue()
{
  static sycl::queue queue;
  return queue;
}

} // namespace pcl::oneapi