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

#ifndef PCL_ONEAPI_UTILS_DEVICE_VECTOR_MATH_HPP_
#define PCL_ONEAPI_UTILS_DEVICE_VECTOR_MATH_HPP_

namespace pcl {
namespace oneapi {
namespace device {
////////////////////////////////
// one element vectors

////////////////////////////////
// two element vectors

////////////////////////////////
// three element vectors

PCL_ONEAPI_ALWAYS_INLINE float
dot(const sycl::float3& v1, const sycl::float3& v2)
{
  return v1.x() * v2.x() + v1.y() * v2.y() + v1.z() * v2.z();
}

PCL_ONEAPI_ALWAYS_INLINE sycl::float3
cross(const sycl::float3& v1, const sycl::float3& v2)
{
  return sycl::float3(v1.y() * v2.z() - v1.z() * v2.y(),
                      v1.z() * v2.x() - v1.x() * v2.z(),
                      v1.x() * v2.y() - v1.y() * v2.x());
}

////////////////////////////////
// four element vectors

PCL_ONEAPI_ALWAYS_INLINE float
dot(const sycl::float4& v1, const sycl::float4& v2)
{
  return v1.x() * v2.x() + v1.y() * v2.y() + v1.z() * v2.z() + v1.w() * v2.w();
}

////////////////////////////////
// alltype binary operarators

////////////////////////////////
// tempalted operations vectors

template <typename T>
PCL_ONEAPI_ALWAYS_INLINE float
norm(const T& val)
{
  return sycl::sqrt(dot(val, val));
}

template <typename T>
PCL_ONEAPI_ALWAYS_INLINE float
inverse_norm(const T& v)
{
  return sycl::rsqrt(dot(v, v));
}

template <typename T>
PCL_ONEAPI_ALWAYS_INLINE T
normalized(const T& v)
{
  return v * inverse_norm(v);
}

template <typename T>
PCL_ONEAPI_ALWAYS_INLINE T
normalized_safe(const T& v)
{
  return (dot(v, v) > 0) ? (v * rsqrtf(dot(v, v))) : v;
}
} // namespace device
} // namespace oneapi
} // namespace pcl

#endif /* PCL_ONEAPI_UTILS_DEVICE_VECTOR_MATH_HPP_ */
