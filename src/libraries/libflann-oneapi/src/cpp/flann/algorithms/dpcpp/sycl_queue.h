#pragma once

#include <sycl/sycl.hpp>

namespace flann
{
inline sycl::queue &default_sycl_queue()
{
    static sycl::queue queue;
    return queue;
}
} // namespace flann