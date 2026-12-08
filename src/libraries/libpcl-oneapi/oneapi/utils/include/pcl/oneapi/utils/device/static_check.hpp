#include <pcl/oneapi/utils/sycl_compat.hpp>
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
 *  Author: Anatoly Baskeheev, Itseez Ltd, (myname.mysurname@mycompany.com)
 */

#ifndef PCL_ONEAPI_DEVICE_STATIC_CHECK_HPP_
#define PCL_ONEAPI_DEVICE_STATIC_CHECK_HPP_

#if defined(SYCL_LANGUAGE_VERSION)
#define __PCL_ONEAPI_HOST_DEVICE__ PCL_ONEAPI_ALWAYS_INLINE
#else
#define __PCL_ONEAPI_HOST_DEVICE__
#endif

namespace pcl {
namespace oneapi {
namespace device {
template <bool expr>
struct Static {};

template <>
struct Static<true> {
  __PCL_ONEAPI_HOST_DEVICE__ static void
  check() {};
};
} // namespace device
} // namespace oneapi

namespace oneapi {
using pcl::oneapi::device::Static;
}
} // namespace pcl

#undef __PCL_ONEAPI_HOST_DEVICE__

#endif /* PCL_ONEAPI_DEVICE_STATIC_CHECK_HPP_ */
