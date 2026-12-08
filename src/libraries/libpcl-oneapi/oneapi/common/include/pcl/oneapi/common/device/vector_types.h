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
 */

#ifndef PCL_ONEAPI_DEVICE_VECTOR_TYPES_H_
#define PCL_ONEAPI_DEVICE_VECTOR_TYPES_H_

#include <sycl/sycl.hpp>

#include <limits>

#define __device_inline__ __inline__ __attribute__((always_inline))

namespace pcl {
namespace oneapi {
namespace device {
template <typename T, typename RT = float>
struct GenericVector {
  T data;

  __device_inline__
  GenericVector()
  {}

  __device_inline__
  GenericVector(RT x, RT y)
  {
    data = {x, y};
  }

  __device_inline__
  GenericVector(RT x, RT y, RT z)
  {
    data = {x, y, z};
  }

  __device_inline__
  GenericVector(sycl::float3 xyz, RT w)
  {
    data = {xyz.x(), xyz.y(), xyz.z(), w};
  }

  __device_inline__
  GenericVector(T rhs)
  {
    data = rhs;
  }

  __device_inline__ RT
  x()
  {
    return data.x();
  }

  __device_inline__ RT
  y()
  {
    return data.y();
  }

  __device_inline__ RT
  z()
  {
    return data.z();
  }

  __device_inline__ RT
  w()
  {
    return data.w();
  }

  __device_inline__ void
  normalize()
  {
    data = sycl::normalize(data);
  }

  __device_inline__ RT
  dot(const T& rhs)
  {
    return sycl::dot(data, rhs);
  }

  __device_inline__ T
  cross(const T& rhs)
  {
    return sycl::cross(data, rhs);
  }

  __device_inline__ bool
  isMuchSmallerThan(float x, float y)
  {
    float prec_sqr =
        std::numeric_limits<float>::epsilon() * std::numeric_limits<float>::epsilon();
    return x * x <= prec_sqr * y * y;
  }

  __device_inline__ T
  unitOrthogonal(void)
  {
    T perp;

    if ((!isMuchSmallerThan(data.x(), data.z())) ||
        (!isMuchSmallerThan(data.y(), data.z()))) {
      sycl::float2 src2 = {data.x(), data.y()};
      float invnm = 1.0f / sycl::length(src2);
      perp.x() = -data.y() * invnm;
      perp.y() = data.x() * invnm;
      perp.z() = 0.0;
    }
    /* if both x and y are close to zero, then the vector is close
     * to the z-axis, so it's far from colinear to the x-axis for instance
     * So we take the crossed product with (1,0,0) and normalize it.
     */
    else {
      sycl::float2 src2 = {data.y(), data.z()};
      float invnm = 1.0f / sycl::length(src2);
      perp.x() = 0.0f;
      perp.y() = -data.z() * invnm;
      perp.z() = data.y() * invnm;
    }
    return perp;
  }

  __device_inline__ void
  operator+=(const RT rhs)
  {
    data += rhs;
  }

  __device_inline__ void
  operator+=(const T& rhs)
  {
    data += rhs;
  }

  __device_inline__ void
  operator-=(const RT rhs)
  {
    data -= rhs;
  }

  __device_inline__ void
  operator-=(const T rhs)
  {
    data -= rhs;
  }

  __device_inline__ void
  operator*(const RT rhs)
  {
    data* rhs;
  }

  __device_inline__ void
  operator=(const T& rhs)
  {
    data = rhs;
  }

  __device_inline__
  operator T() const
  {
    return data;
  }
};
}; // namespace device
}; // namespace oneapi
}; // namespace pcl

using vec2f = pcl::oneapi::device::GenericVector<sycl::float2>;
using vec3f = pcl::oneapi::device::GenericVector<sycl::float3>;
using vec4f = pcl::oneapi::device::GenericVector<sycl::float4>;
using vec2d = pcl::oneapi::device::GenericVector<sycl::double2, double>;
using vec3d = pcl::oneapi::device::GenericVector<sycl::double3, double>;
using vec4d = pcl::oneapi::device::GenericVector<sycl::double4, double>;

#endif // PCL_ONEAPI_DEVICE_VECTOR_TYPES_H_
